#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebKit/WebKit.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include "../../fb2k.h"
#include "../../core/log.h"
#include "../../web/host.h"
#include "mcp/mcp.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace jsp {
int mac_popup_menu(NSView* view, NSPoint at, const Menu& menu);
}

using namespace jsp::web;
using WebRect = jsp::web::Rect;

namespace {

NSString* ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
std::string u8(NSString* s) { return [s isKindOfClass:NSString.class] && s.UTF8String ? s.UTF8String : ""; }

constexpr GUID kWebUiGuid = { 0x8A3F5C21, 0x6D4E, 0x4B97, { 0xA1, 0x0C, 0x3E, 0x72, 0xD9, 0x58, 0x46, 0xB3 } };
constexpr CGFloat kTitlebarHeight = 46;
NSString* const kScheme = @"webui";
constexpr int kPagePort = 41790;
constexpr int kPagePortTries = 10;

class MacWebWindow;
std::vector<std::unique_ptr<MacWebWindow>>& live() {
    static std::vector<std::unique_ptr<MacWebWindow>> w;
    return w;
}

}

@interface JspWebView : WKWebView
@property (nonatomic, copy) NSString* bridgeScript;
@property (nonatomic, assign) BOOL restoring;
@property (nonatomic, copy) NSArray<NSValue*>* dragRegions;
@property (nonatomic, copy) NSArray<NSValue*>* noDragRegions;
@property (nonatomic, strong) NSEvent* lastMouseDown;
@property (nonatomic, copy) NSArray<NSString*>* dropPaths;
@property (nonatomic, copy) NSString* dropSession;
@property (nonatomic, copy) NSString* dropSource;
@end

@interface JspWebWindowDelegate : NSObject <NSWindowDelegate>
@property (nonatomic, assign) MacWebWindow* owner;
@end

@interface JspWebNSWindow : NSWindow
@end

@interface JspTrayTarget : NSObject
@property (nonatomic, copy) NSArray<NSString*>* ids;
- (void)chosen:(NSMenuItem*)item;
@end

@interface JspDockProgress : NSView
@property (nonatomic, copy) NSString* state;
@property (nonatomic, assign) double value;
@end

@interface JspWebController : NSObject <WKScriptMessageHandlerWithReply, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate>
@end

@interface JspWebScheme : NSObject <WKURLSchemeHandler>
@property (nonatomic, strong) NSHashTable* live;
@end

namespace {

JspWebController* g_controller;
JspWebScheme* g_scheme;

double scale_of(NSWindow* w) {
    NSScreen* s = w.screen ?: NSScreen.mainScreen;
    return s.backingScaleFactor > 0 ? s.backingScaleFactor : 1;
}

CGFloat primary_top() { return NSMaxY(NSScreen.screens.firstObject.frame); }

WebRect to_pixels(NSWindow* w, NSRect f) {
    const double k = scale_of(w);
    return { std::round(f.origin.x * k), std::round((primary_top() - NSMaxY(f)) * k), std::round(f.size.width * k), std::round(f.size.height * k) };
}

NSRect from_pixels(NSWindow* w, const WebRect& px) {
    const double k = scale_of(w);
    NSRect r = NSMakeRect(px.x / k, 0, px.w / k, px.h / k);
    r.origin.y = primary_top() - px.y / k - r.size.height;
    return r;
}

bool fullscreen(NSWindow* w) { return (w.styleMask & NSWindowStyleMaskFullScreen) != 0; }

NSArray<NSValue*>* ns_rects(const std::vector<WebRect>& list) {
    NSMutableArray* out = [NSMutableArray new];
    for (const WebRect& r : list) [out addObject:[NSValue valueWithRect:NSMakeRect(r.x, r.y, r.w, r.h)]];
    return out;
}

PageServer g_pages;
bool g_cookieReady = false;
NSMutableArray<dispatch_block_t>* g_waiting;

NSURL* page_url(const std::string& page) {
    std::string p = page.empty() ? "index.html" : page;
    while (!p.empty() && (p[0] == '/' || p[0] == '.')) p.erase(0, 1);
    return [NSURL URLWithString:ns((g_pages.running() ? g_pages.origin() + "/" : std::string("webui://app/")) + p)];
}

bool our_page(NSString* scheme, NSString* host, NSInteger port) {
    if ([scheme isEqualToString:kScheme]) return true;
    return g_pages.running() && [scheme isEqualToString:@"http"] && [host isEqualToString:@"127.0.0.1"] && port == g_pages.port();
}

void when_ready(dispatch_block_t load) {
    if (g_cookieReady || !g_pages.running()) return load();
    if (!g_waiting) g_waiting = [NSMutableArray new];
    [g_waiting addObject:load];
}

void serve_page(const PageRequest& req, std::function<void(Response)> done) {
    const std::string url = g_pages.origin() + req.target;
    auto it = req.headers.find("if-none-match");
    const std::string etag = it == req.headers.end() ? std::string() : it->second;
    const double queued = now_ms();
    dispatch_async(dispatch_get_main_queue(), ^{
        note_page_wait(now_ms() - queued);
        serve(url, etag, done);
    });
}

void start_pages() {
    if (g_pages.running()) return;
    std::string error;
    if (!g_pages.start(kPagePort, kPagePortTries, pui::mcp::random_token(), serve_page, error)) {
        jsp::log::warn("web", "pages stay on webui:// (" + error + "); YouTube embeds will not play");
        return;
    }
    if (g_pages.port() != kPagePort) jsp::log::warn("web", "port " + std::to_string(kPagePort) + " is taken: the page's saved data is kept per port");
    jsp::log::info("web", "pages served on " + g_pages.origin());
    g_cookieReady = false;
    NSHTTPCookie* cookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookieDomain: @"127.0.0.1", NSHTTPCookiePath: @"/", NSHTTPCookieName: ns(kPageCookie), NSHTTPCookieValue: ns(g_pages.token()),
        NSHTTPCookieSameSitePolicy: NSHTTPCookieSameSiteLax, @"HttpOnly": @"TRUE"
    }];
    [WKWebsiteDataStore.defaultDataStore.httpCookieStore setCookie:cookie completionHandler:^{
        g_cookieReady = true;
        NSArray<dispatch_block_t>* pending = g_waiting;
        g_waiting = nil;
        for (dispatch_block_t b in pending) b();
    }];
}

void stop_pages() {
    g_pages.stop();
    g_cookieReady = false;
    g_waiting = nil;
}

bool needs_migration() { return g_pages.running() && !origin_migrated(); }

void ensure_globals() {
    if (g_controller) return;
    g_controller = [JspWebController new];
    g_scheme = [JspWebScheme new];
}

JspWebView* make_view(NSRect frame, const std::string& wid) {
    ensure_globals();
    WKWebViewConfiguration* c = [WKWebViewConfiguration new];
    [c setURLSchemeHandler:g_scheme forURLScheme:kScheme];
    [c setURLSchemeHandler:g_scheme forURLScheme:@"fb2k"];
    WKUserContentController* ucc = [WKUserContentController new];
    [ucc addScriptMessageHandlerWithReply:g_controller contentWorld:WKContentWorld.pageWorld name:@"fb2k"];
    [ucc addScriptMessageHandler:g_controller contentWorld:WKContentWorld.pageWorld name:@"fb2kSub"];
    [ucc addScriptMessageHandler:g_controller contentWorld:WKContentWorld.pageWorld name:@"fb2kLog"];
    [ucc addScriptMessageHandler:g_controller contentWorld:WKContentWorld.pageWorld name:@"fb2kMigrate"];
    NSString* js = ns(bridge_script(platform_name(), bridge_transport(), template_wants_gf() ? gf_info(wid) : Json()));
    [ucc addUserScript:[[WKUserScript alloc] initWithSource:js injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
    c.userContentController = ucc;
    c.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    c.preferences.javaScriptCanOpenWindowsAutomatically = NO;
    [c.preferences setValue:@YES forKey:@"developerExtrasEnabled"];
    if (@available(macOS 12.3, *)) c.preferences.elementFullscreenEnabled = YES;
    JspWebView* v = [[JspWebView alloc] initWithFrame:frame configuration:c];
    v.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    v.navigationDelegate = g_controller;
    v.UIDelegate = g_controller;
    v.allowsBackForwardNavigationGestures = NO;
    v.allowsMagnification = NO;
    [v setValue:@NO forKey:@"drawsBackground"];
    if (@available(macOS 13.3, *)) v.inspectable = YES;
    v.bridgeScript = js;
    return v;
}

class MacWebWindow : public WebWindow {
public:
    NSWindow* window = nil;
    JspWebView* view = nil;
    JspWebWindowDelegate* delegate = nil;
    NSValue* savedFrame = nil;
    double band = kTitlebarHeight;
    bool pageFullscreen = false, enteredForPage = false;

    MacWebWindow(std::string wid, NSWindow* w, NSURL* url) {
        id = std::move(wid);
        window = w;
        view = make_view([w.contentView bounds], id);
        [w.contentView addSubview:view];
        delegate = [JspWebWindowDelegate new];
        delegate.owner = this;
        w.delegate = delegate;
        load(url);
    }

    MacWebWindow(std::string wid, NSView* host, NSURL* url) {
        id = std::move(wid);
        panel = true;
        view = make_view(host.bounds, id);
        [host addSubview:view];
        load(url);
    }

    void load(NSURL* url) {
        __weak JspWebView* v = view;
        when_ready(^{ [v loadRequest:[NSURLRequest requestWithURL:url]]; });
    }

    void restore_storage(const Json& items) {
        if (items.keys().empty()) return;
        view.restoring = YES;
        [view.configuration.userContentController addUserScript:[[WKUserScript alloc] initWithSource:ns(restore_script(items, g_pages.origin()))
                                                                                         injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                                                      forMainFrameOnly:YES]];
    }

    void restored() {
        if (!view.restoring) return;
        view.restoring = NO;
        WKUserContentController* ucc = view.configuration.userContentController;
        [ucc removeAllUserScripts];
        [ucc addUserScript:[[WKUserScript alloc] initWithSource:view.bridgeScript injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
    }

    void teardown() {
        [view.configuration.userContentController removeAllScriptMessageHandlers];
        [view stopLoading];
        window.delegate = nil;
        delegate.owner = nullptr;
    }

    void run_script(const std::string& js) override { [view evaluateJavaScript:ns(js) completionHandler:nil]; }

    WindowState state() override {
        WindowState s;
        const bool native = fullscreen(window);
        s.fullscreen = native && pageFullscreen;
        s.minimized = window.isMiniaturized;
        s.maximized = !s.fullscreen && !s.minimized && (native || window.isZoomed);
        s.focused = window.isKeyWindow;
        s.topmost = window.level > NSNormalWindowLevel;
        s.bounds = to_pixels(window, window.frame);
        return s;
    }

    void set_bounds(const WebRect& px) override { [window setFrame:from_pixels(window, px) display:YES animate:NO]; }

    WebRect set_min_size(double w, double h) override {
        const double k = scale_of(window);
        const NSSize s = NSMakeSize(std::floor(w / k), std::floor(h / k));
        window.contentMinSize = s;
        NSRect cr = [window contentRectForFrameRect:window.frame];
        if (cr.size.width < s.width || cr.size.height < s.height) {
            cr.size.width = std::max(cr.size.width, s.width);
            cr.size.height = std::max(cr.size.height, s.height);
            [window setFrame:[window frameRectForContentRect:cr] display:YES];
        }
        return { 0, 0, s.width * k, s.height * k };
    }

    void set_frameless(bool on) override {
        frameless = on;
        if (fullscreen(window)) return;
        if (on) {
            window.styleMask |= NSWindowStyleMaskFullSizeContentView;
            window.titlebarAppearsTransparent = YES;
            window.titleVisibility = NSWindowTitleHidden;
        } else {
            window.styleMask &= ~NSWindowStyleMaskFullSizeContentView;
            window.titlebarAppearsTransparent = NO;
            window.titleVisibility = NSWindowTitleVisible;
        }
        view.frame = [window.contentView bounds];
        place_traffic_lights();
        dispatch_async(dispatch_get_main_queue(), ^{ if (find_window(id) == this) place_traffic_lights(); });
    }

    void place_traffic_lights() {
        NSButton* close = [window standardWindowButton:NSWindowCloseButton];
        NSView* container = close.superview.superview;
        if (!close || !container || fullscreen(window) || !frameless) return;
        const CGFloat height = band > 0 ? band : kTitlebarHeight;
        NSRect cf = container.frame;
        cf.size.height = height;
        cf.origin.y = NSHeight(window.frame) - height;
        container.frame = cf;
        CGFloat x = 14;
        for (NSWindowButton kind : { NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton }) {
            NSButton* b = [window standardWindowButton:kind];
            [b setFrameOrigin:NSMakePoint(x, std::round((height - NSHeight(b.frame)) / 2))];
            x += 20;
        }
    }

    void minimize() override {
        if (main && tray_state().hideOnMinimize) [window orderOut:nil];
        else [window miniaturize:nil];
    }

    void maximize() override {
        if (fullscreen(window)) [window toggleFullScreen:nil];
        else if (!window.isZoomed) [window zoom:nil];
    }

    void restore() override {
        if (window.isMiniaturized) [window deminiaturize:nil];
        else if (fullscreen(window)) [window toggleFullScreen:nil];
        else if (window.isZoomed) [window zoom:nil];
    }

    void close() override {
        [window performClose:nil];
        if (window.isVisible) [window close];
    }

    void focus() override {
        [NSApp activateIgnoringOtherApps:YES];
        if (window.isMiniaturized) [window deminiaturize:nil];
        [window makeKeyAndOrderFront:nil];
    }

    NSVisualEffectView* effect = nil;

    bool set_backdrop(const std::string& kind, bool dark) override {
        if (kind == "none") {
            [effect removeFromSuperview];
            effect = nil;
            return true;
        }
        if (!effect) {
            effect = [[NSVisualEffectView alloc] initWithFrame:window.contentView.bounds];
            effect.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            effect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
            effect.state = NSVisualEffectStateActive;
            [window.contentView addSubview:effect positioned:NSWindowBelow relativeTo:view];
        }
        effect.material = kind == "acrylic" ? NSVisualEffectMaterialHUDWindow : kind == "mica-alt" ? NSVisualEffectMaterialSidebar : NSVisualEffectMaterialUnderWindowBackground;
        effect.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        return true;
    }

    void set_title(const std::string& t) override { window.title = ns(t); }
    std::string title() override { return u8(window.title); }

    void start_drag() override {
        NSEvent* e = view.lastMouseDown;
        if (e && (NSEvent.pressedMouseButtons & 1)) [window performWindowDragWithEvent:e];
    }

    void set_fullscreen(bool on) override {
        pageFullscreen = on;
        if (window.styleMask & NSWindowStyleMaskTitled) {
            if (on && !fullscreen(window)) {
                enteredForPage = true;
                [window toggleFullScreen:nil];
            } else if (!on && fullscreen(window) && enteredForPage) {
                [window toggleFullScreen:nil];
            } else {
                emit_window_state(this);
            }
            return;
        }
        if (fullscreen(window) == on) return;
        if (on) {
            savedFrame = [NSValue valueWithRect:window.frame];
            [window setFrame:(window.screen ?: NSScreen.mainScreen).frame display:YES];
        } else if (savedFrame) {
            [window setFrame:savedFrame.rectValue display:YES];
        }
    }

    void set_always_on_top(bool on) override { window.level = on ? NSFloatingWindowLevel : NSNormalWindowLevel; }

    void set_drag_regions(std::vector<WebRect> regions, bool exclude) override {
        if (exclude) view.noDragRegions = ns_rects(regions);
        else view.dragRegions = ns_rects(regions);
    }

    void reload() override {
        NSURL* target = page_url(main ? "index.html" : url);
        __weak JspWebView* v = view;
        NSSet* caches = [NSSet setWithObjects:WKWebsiteDataTypeMemoryCache, WKWebsiteDataTypeDiskCache, nil];
        [v.configuration.websiteDataStore removeDataOfTypes:caches modifiedSince:NSDate.distantPast completionHandler:^{
            when_ready(^{ [v loadRequest:[NSURLRequest requestWithURL:target]]; });
        }];
    }

    void titlebar_double_click() override {
        NSString* action = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
        if ([action isEqualToString:@"Minimize"]) [window miniaturize:nil];
        else if (![action isEqualToString:@"None"]) [window zoom:nil];
    }
    void set_chrome_band(double cssHeight) override {
        band = cssHeight > 0 ? cssHeight * view.pageZoom : kTitlebarHeight;
        place_traffic_lights();
    }
    bool supports_css_drag() override { return true; }
    void capture(std::function<void(std::string)> done) override {
        auto finish = std::make_shared<std::function<void(std::string)>>(std::move(done));
        [view takeSnapshotWithConfiguration:[WKSnapshotConfiguration new]
                          completionHandler:^(NSImage* image, NSError*) {
                              std::string png;
                              if (CGImageRef cg = [image CGImageForProposedRect:nil context:nil hints:nil]) {
                                  NSData* data = [[[NSBitmapImageRep alloc] initWithCGImage:cg] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                                  png.assign(static_cast<const char*>(data.bytes), data.length);
                              }
                              (*finish)(std::move(png));
                          }];
    }
    double zoom() override { return view.pageZoom; }
    double set_zoom(double z) override {
        view.pageZoom = z;
        return view.pageZoom;
    }
    double scale() override { return scale_of(window); }
    void set_background(const std::string& color) override {
        unsigned rgb = 0;
        if (color.size() == 7 && color[0] == '#' && std::sscanf(color.c_str() + 1, "%06x", &rgb) == 1)
            window.backgroundColor = [NSColor colorWithSRGBRed:((rgb >> 16) & 255) / 255.0 green:((rgb >> 8) & 255) / 255.0 blue:(rgb & 255) / 255.0 alpha:1];
    }

    Json drop() override {
        if (!view.dropSession.length) return Json::object().set("sessionId", "").set("paths", Json::array()).set("resolvedPaths", Json::array());
        Json paths = Json::array(), resolved = Json::array();
        for (NSString* p in view.dropPaths) {
            paths.push(u8(p));
            NSURL* u = [NSURL fileURLWithPath:p];
            NSNumber* alias = nil;
            [u getResourceValue:&alias forKey:NSURLIsAliasFileKey error:nil];
            NSURL* r = alias.boolValue ? [NSURL URLByResolvingAliasFileAtURL:u options:NSURLBookmarkResolutionWithoutUI error:nil] : nil;
            resolved.push(r.path ? Json(u8(r.path)) : Json());
        }
        return Json::object().set("sessionId", u8(view.dropSession)).set("paths", paths).set("resolvedPaths", resolved).set("source", u8(view.dropSource ?: @"external"));
    }
};

class MacWebPanel final : public MacWebWindow {
public:
    using MacWebWindow::MacWebWindow;
    WindowState state() override {
        WindowState s;
        s.focused = window.isKeyWindow && view.window.firstResponder == view;
        if (window) s.bounds = to_pixels(window, [window convertRectToScreen:[view convertRect:view.bounds toView:nil]]);
        return s;
    }
    void set_bounds(const WebRect&) override {}
    WebRect set_min_size(double, double) override { return {}; }
    void set_frameless(bool) override {}
    void minimize() override {}
    void maximize() override {}
    void restore() override {}
    void close() override {}
    void focus() override { [view.window makeFirstResponder:view]; }
    void set_title(const std::string&) override {}
    std::string title() override { return "Web Panel"; }
    void start_drag() override {}
    void set_fullscreen(bool) override {}
    void set_always_on_top(bool) override {}
    void titlebar_double_click() override {}
    void set_chrome_band(double) override {}
    bool supports_css_drag() override { return false; }
    void set_background(const std::string&) override {}
    bool set_backdrop(const std::string&, bool) override { return false; }
};

MacWebWindow* window_for(WKWebView* v) {
    for (auto& w : live())
        if (w->view == v) return w.get();
    return nullptr;
}

void forget(MacWebWindow* w) {
    auto& l = live();
    const auto it = std::find_if(l.begin(), l.end(), [w](const auto& x) { return x.get() == w; });
    if (it == l.end()) return;
    detach(w);
    w->teardown();
    MacWebWindow* raw = it->release();
    l.erase(it);
    dispatch_async(dispatch_get_main_queue(), ^{ delete raw; });
    if (live().empty()) {
        stop_pages();
        stop();
    }
}

NSWindow* new_window(NSRect content, NSWindowStyleMask mask) {
    NSWindow* w = [[JspWebNSWindow alloc] initWithContentRect:content styleMask:mask backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed = NO;
    w.backgroundColor = [NSColor colorWithCalibratedWhite:0.07 alpha:1];
    w.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
    return w;
}

MacWebWindow* add(std::unique_ptr<MacWebWindow> w) {
    MacWebWindow* raw = w.get();
    live().push_back(std::move(w));
    attach(raw);
    return raw;
}

NSWindow* create_main_window() {
    start();
    start_pages();
    NSWindow* win = new_window(NSMakeRect(0, 0, 1280, 800), NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable);
    win.title = @"foobar2000";
    win.minSize = NSMakeSize(480, 320);
    if (![win setFrameUsingName:@"foo_js_panel.webui.main"]) [win center];
    win.frameAutosaveName = @"foo_js_panel.webui.main";
    NSURL* first = needs_migration() ? [NSURL URLWithString:ns(std::string("webui://app") + kMigratePage)] : page_url("index.html");
    MacWebWindow* w = add(std::make_unique<MacWebWindow>("main", win, first));
    w->main = true;
    if (needs_migration())
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            MacWebWindow* m = static_cast<MacWebWindow*>(find_window("main"));
            if (!m || ![m->view.URL.scheme isEqualToString:kScheme] || u8(m->view.URL.path) != kMigratePage) return;
            jsp::log::warn("web", "the saved page values could not be read; trying again next start");
            m->load(page_url("index.html"));
        });
    [win makeKeyAndOrderFront:nil];
    return win;
}

void shutdown_all() {
    for (auto& w : live()) {
        detach(w.get());
        w->teardown();
        if (!w->panel) [w->window close];
    }
    live().clear();
    stop_pages();
    stop();
}

}

@implementation JspWebView
- (NSPoint)pagePoint:(NSEvent*)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (!self.isFlipped) p.y = self.bounds.size.height - p.y;
    return p;
}
static BOOL in_rects(NSArray<NSValue*>* rects, NSPoint p) {
    for (NSValue* v in rects)
        if (NSPointInRect(p, v.rectValue)) return YES;
    return NO;
}
- (void)mouseDown:(NSEvent*)e {
    self.lastMouseDown = e;
    NSPoint p = [self pagePoint:e];
    if (in_rects(self.dragRegions, p) && !in_rects(self.noDragRegions, p)) {
        if (e.clickCount == 2) {
            NSString* action = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
            if ([action isEqualToString:@"Minimize"]) [self.window miniaturize:nil];
            else if (![action isEqualToString:@"None"]) [self.window zoom:nil];
        } else {
            [self.window performWindowDragWithEvent:e];
        }
        return;
    }
    [super mouseDown:e];
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (void)recordDrop:(id<NSDraggingInfo>)info {
    static int seq = 0;
    NSArray<NSURL*>* urls = [info.draggingPasteboard readObjectsForClasses:@[ NSURL.class ] options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    NSMutableArray* paths = [NSMutableArray new];
    for (NSURL* u in urls) [paths addObject:u.path];
    self.dropPaths = paths;
    self.dropSession = [NSString stringWithFormat:@"drag-%d", ++seq];
    id src = info.draggingSource;
    self.dropSource = src == nil ? @"external" : (src == self ? @"self" : @"other-window");
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    [self recordDrop:info];
    return [super draggingEntered:info];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    [self recordDrop:info];
    if (MacWebWindow* w = window_for(self); w && subscribed("window.filesDropped")) {
        Json paths = Json::array();
        for (NSString* p in self.dropPaths) paths.push(u8(p));
        emit_to(w->id, "window.filesDropped", Json::object().set("paths", paths));
    }
    return [super performDragOperation:info];
}
@end

@implementation JspWebNSWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
- (void)miniaturize:(id)sender {
    JspWebWindowDelegate* d = [self.delegate isKindOfClass:JspWebWindowDelegate.class] ? (JspWebWindowDelegate*)self.delegate : nil;
    if (d.owner && d.owner->main && tray_state().hideOnMinimize) {
        [self orderOut:nil];
        return;
    }
    [super miniaturize:sender];
}
@end

@implementation JspTrayTarget
- (void)chosen:(NSMenuItem*)item {
    if (item.tag == -1) show_main_window();
    else if (item.tag >= 0 && item.tag < (NSInteger)self.ids.count) tray_chosen(u8(self.ids[item.tag]));
}
@end

@implementation JspDockProgress
- (void)drawRect:(NSRect)dirty {
    [NSApp.applicationIconImage drawInRect:self.bounds];
    if (!self.state.length || [self.state isEqualToString:@"none"]) return;
    const NSRect b = self.bounds;
    const NSRect track = NSMakeRect(b.size.width * 0.1, b.size.height * 0.08, b.size.width * 0.8, b.size.height * 0.1);
    [[NSColor colorWithWhite:0 alpha:0.6] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:track xRadius:track.size.height / 2 yRadius:track.size.height / 2] fill];
    const bool spin = [self.state isEqualToString:@"indeterminate"];
    NSRect bar = NSInsetRect(track, 2, 2);
    bar.size.width = spin ? bar.size.width : std::max(bar.size.height, bar.size.width * self.value);
    NSColor* fill = [self.state isEqualToString:@"paused"] ? NSColor.systemYellowColor : [self.state isEqualToString:@"error"] ? NSColor.systemRedColor : spin ? NSColor.systemGrayColor : NSColor.controlAccentColor;
    [fill setFill];
    [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:bar.size.height / 2 yRadius:bar.size.height / 2] fill];
}
@end

@implementation JspWebWindowDelegate
- (void)state {
    if (self.owner) emit_window_state(self.owner);
}
- (void)windowDidResize:(NSNotification*)n {
    if (self.owner) self.owner->place_traffic_lights();
    [self state];
}
- (void)windowDidMiniaturize:(NSNotification*)n { [self state]; }
- (void)windowDidDeminiaturize:(NSNotification*)n { [self state]; }
- (void)windowDidEnterFullScreen:(NSNotification*)n {
    if (self.owner) self.owner->run_script("document.documentElement.classList.add('mac-fullscreen')");
    [self state];
}
- (void)windowDidExitFullScreen:(NSNotification*)n {
    if (self.owner) {
        self.owner->pageFullscreen = false;
        self.owner->enteredForPage = false;
        self.owner->run_script("document.documentElement.classList.remove('mac-fullscreen')");
        if (self.owner->frameless) self.owner->set_frameless(true);
    }
    [self state];
}
- (void)windowDidEndLiveResize:(NSNotification*)n {
    if (self.owner) self.owner->place_traffic_lights();
}
- (void)activated:(BOOL)on {
    if (!self.owner) return;
    self.owner->place_traffic_lights();
    emit_to(self.owner->id, "window:activated", Json::object().set("active", (bool)on));
    [self state];
}
- (void)windowDidBecomeKey:(NSNotification*)n { [self activated:YES]; }
- (void)windowDidResignKey:(NSNotification*)n { [self activated:NO]; }
- (BOOL)windowShouldClose:(NSWindow*)sender {
    if (self.owner && self.owner->main && tray_state().hideOnClose) {
        [sender orderOut:nil];
        return NO;
    }
    return YES;
}
- (void)windowWillClose:(NSNotification*)n {
    MacWebWindow* w = self.owner;
    if (!w || w->main) return;
    const std::string wid = w->id;
    forget(w);
    emit("window:popupClosed", Json::object().set("windowId", wid));
}
@end

@implementation JspWebScheme
- (instancetype)init {
    if ((self = [super init])) _live = [NSHashTable weakObjectsHashTable];
    return self;
}
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)task {
    [self.live addObject:task];
    if ([task.request.URL.scheme isEqualToString:kScheme] && u8(task.request.URL.path) == kMigratePage) {
        NSData* data = [ns(migrate_page("window.webkit.messageHandlers.fb2kMigrate.postMessage(s);")) dataUsingEncoding:NSUTF8StringEncoding];
        NSHTTPURLResponse* resp = [[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1"
                                                            headerFields:@{ @"Content-Type": @"text/html; charset=utf-8", @"Cache-Control": @"no-store" }];
        [self.live removeObject:task];
        [task didReceiveResponse:resp];
        [task didReceiveData:data];
        [task didFinish];
        return;
    }
    NSString* etag = [task.request valueForHTTPHeaderField:@"If-None-Match"];
    __weak JspWebScheme* weakSelf = self;
    serve(u8(task.request.URL.absoluteString), u8(etag), [weakSelf, task](Response r) {
        NSData* data = [NSData dataWithBytes:r.body.data() length:r.body.size()];
        NSMutableDictionary* h = [@{ @"Content-Type": ns(r.mime), @"Access-Control-Allow-Origin": @"*", @"Cache-Control": ns(r.cache),
                                     @"Content-Length": [NSString stringWithFormat:@"%lu", (unsigned long)data.length] } mutableCopy];
        if (!r.etag.empty()) h[@"ETag"] = ns(r.etag);
        const int status = r.status;
        dispatch_async(dispatch_get_main_queue(), ^{
            JspWebScheme* s = weakSelf;
            if (!s || ![s.live containsObject:task]) return;
            [s.live removeObject:task];
            NSHTTPURLResponse* resp = [[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:status HTTPVersion:@"HTTP/1.1" headerFields:h];
            [task didReceiveResponse:resp];
            if (data.length) [task didReceiveData:data];
            [task didFinish];
        });
    });
}
- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task {
    [self.live removeObject:task];
}
@end

static BOOL trusted(WKFrameInfo* f) { return f.isMainFrame && our_page(f.securityOrigin.protocol, f.securityOrigin.host, f.securityOrigin.port); }

static void finish_migration(MacWebWindow* w, const Json& items) {
    mark_origin_migrated(items.keys().size(), g_pages.origin());
    if (!w) return;
    w->restore_storage(items);
    w->load(page_url("index.html"));
}

static Json body_json(WKScriptMessage* msg) {
    Json j;
    if ([msg.body isKindOfClass:NSString.class] && Json::parse(u8(msg.body), j) && j.is_object()) return j;
    return Json::object();
}

@implementation JspWebController
- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)msg replyHandler:(void (^)(id, NSString*))reply {
    if (!trusted(msg.frameInfo)) {
        reply(nil, @"the bridge is not available here");
        return;
    }
    const Json body = body_json(msg);
    MacWebWindow* w = window_for(msg.webView);
    dispatch(body["method"].as_string(), body["params"], w ? w->id : "main", [reply](Json r) { reply(ns(r.dump()), nil); });
}
- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)msg {
    if (!trusted(msg.frameInfo)) return;
    const Json body = body_json(msg);
    MacWebWindow* w = window_for(msg.webView);
    if ([msg.name isEqualToString:@"fb2kMigrate"]) {
        Json items;
        if (!w || !w->main || !needs_migration() || ![msg.frameInfo.securityOrigin.protocol isEqualToString:kScheme]) return;
        if (!([msg.body isKindOfClass:NSString.class] && Json::parse(u8(msg.body), items) && items.is_object())) items = Json::object();
        finish_migration(w, items);
        return;
    }
    if ([msg.name isEqualToString:@"fb2kLog"]) {
        log_page(w ? w->id : "", body["level"].as_string(), body["text"].as_string());
        return;
    }
    if (w && body["event"].is_string()) subscribe(w, body["event"].as_string(), body["on"].as_bool());
}
- (void)webView:(WKWebView*)wv decidePolicyForNavigationAction:(WKNavigationAction*)a decisionHandler:(void (^)(WKNavigationActionPolicy))h {
    NSURL* u = a.request.URL;
    NSString* scheme = u.scheme.lowercaseString;
    MacWebWindow* w = window_for(wv);
    const BOOL external = ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) && !our_page(scheme, u.host, u.port.integerValue);
    const BOOL webPopup = w && !w->main && w->url.rfind("http", 0) == 0;
    if ((a.targetFrame.isMainFrame && external && !webPopup) || [scheme isEqualToString:@"mailto"] || [scheme isEqualToString:@"tel"]) {
        [NSWorkspace.sharedWorkspace openURL:u];
        h(WKNavigationActionPolicyCancel);
        return;
    }
    h(WKNavigationActionPolicyAllow);
}
- (void)webView:(WKWebView*)wv didFinishNavigation:(WKNavigation*)nav {
    MacWebWindow* w = window_for(wv);
    if (w && our_page(wv.URL.scheme, wv.URL.host, wv.URL.port.integerValue) && ![wv.URL.scheme isEqualToString:kScheme]) {
        w->restored();
        page_loaded(w->id);
    }
}
- (WKWebView*)webView:(WKWebView*)wv createWebViewWithConfiguration:(WKWebViewConfiguration*)c forNavigationAction:(WKNavigationAction*)a windowFeatures:(WKWindowFeatures*)f {
    if (a.request.URL) [NSWorkspace.sharedWorkspace openURL:a.request.URL];
    return nil;
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)wv {
    jsp::log::warn("web", "the page's content process ended; reloading");
    [wv reload];
}
- (void)webView:(WKWebView*)wv runJavaScriptAlertPanelWithMessage:(NSString*)m initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(void))h {
    NSAlert* a = [NSAlert new];
    a.messageText = m ?: @"";
    [a runModal];
    h();
}
- (void)webView:(WKWebView*)wv runJavaScriptConfirmPanelWithMessage:(NSString*)m initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(BOOL))h {
    NSAlert* a = [NSAlert new];
    a.messageText = m ?: @"";
    [a addButtonWithTitle:@"OK"];
    [a addButtonWithTitle:@"Cancel"];
    h([a runModal] == NSAlertFirstButtonReturn);
}
- (void)webView:(WKWebView*)wv runOpenPanelWithParameters:(WKOpenPanelParameters*)p initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(NSArray<NSURL*>*))h {
    NSOpenPanel* op = [NSOpenPanel openPanel];
    op.allowsMultipleSelection = p.allowsMultipleSelection;
    op.canChooseDirectories = p.allowsDirectories;
    [op beginSheetModalForWindow:wv.window completionHandler:^(NSModalResponse r) { h(r == NSModalResponseOK ? op.URLs : nil); }];
}
@end

namespace jsp::web {

std::string platform_name() { return "macos"; }

namespace {

NSStatusItem* g_status = nil;
JspTrayTarget* g_trayTarget = nil;
std::string g_statusIconKey;
JspDockProgress* g_dock = nil;

NSImage* status_image(const TrayState& t) {
    NSImage* img = nil;
    if (!t.player) {
        NSImage* ico = [[NSImage alloc] initWithData:[NSData dataWithBytes:t.icon.data() length:t.icon.size()]];
        NSImageRep* best = nil;
        for (NSImageRep* r in ico.representations)
            if (!best || (best.pixelsWide < 36 ? r.pixelsWide > best.pixelsWide : (r.pixelsWide >= 36 && r.pixelsWide < best.pixelsWide))) best = r;
        if (best) {
            img = [[NSImage alloc] initWithSize:NSMakeSize(best.pixelsWide, best.pixelsHigh)];
            [img addRepresentation:best];
        }
    }
    if (!img) img = [NSApp.applicationIconImage copy];
    img.size = NSMakeSize(18, 18);
    return img;
}

}

void tray_update() {
    const TrayState& t = tray_state();
    if (!t.shown) {
        if (g_status) [NSStatusBar.systemStatusBar removeStatusItem:g_status];
        g_status = nil;
        g_statusIconKey.clear();
        return;
    }
    if (!g_status) g_status = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    if (!g_trayTarget) g_trayTarget = [JspTrayTarget new];
    const std::string key = t.player ? std::string("player") : "ico:" + t.icon;
    if (key != g_statusIconKey) {
        g_status.button.image = status_image(t);
        g_statusIconKey = key;
    }
    g_status.button.toolTip = ns(t.tooltip.empty() ? std::string("foobar2000") : t.tooltip);
    NSMenu* menu = [NSMenu new];
    menu.autoenablesItems = NO;
    NSMutableArray<NSString*>* ids = [NSMutableArray new];
    for (const TrayItem& it : t.items) {
        if (it.separator) {
            [menu addItem:NSMenuItem.separatorItem];
            continue;
        }
        NSMenuItem* mi = [[NSMenuItem alloc] initWithTitle:ns(it.label) action:@selector(chosen:) keyEquivalent:@""];
        mi.target = g_trayTarget;
        mi.tag = (NSInteger)ids.count;
        mi.enabled = it.enabled && !it.title;
        mi.state = it.checked ? NSControlStateValueOn : NSControlStateValueOff;
        [ids addObject:ns(it.id)];
        [menu addItem:mi];
    }
    if (!menu.numberOfItems) {
        NSMenuItem* show = [[NSMenuItem alloc] initWithTitle:@"Show foobar2000" action:@selector(chosen:) keyEquivalent:@""];
        show.target = g_trayTarget;
        show.tag = -1;
        [menu addItem:show];
    }
    g_trayTarget.ids = ids;
    g_status.menu = menu;
}

void show_main_window() {
    if (WebWindow* w = find_window("main")) w->focus();
}

void hide_main_window() {
    if (auto* w = static_cast<MacWebWindow*>(find_window("main"))) [w->window orderOut:nil];
}

bool taskbar_buttons(const std::vector<TaskbarButton>&) { return false; }

bool taskbar_progress(const std::string& state, double value) {
    NSDockTile* tile = NSApp.dockTile;
    if (state == "none") {
        if (g_dock) {
            tile.contentView = nil;
            g_dock = nil;
            [tile display];
        }
        return true;
    }
    const double rounded = std::round(value * 100) / 100;
    if (g_dock && [g_dock.state isEqualToString:ns(state)] && g_dock.value == rounded) return true;
    if (!g_dock) {
        g_dock = [[JspDockProgress alloc] initWithFrame:NSMakeRect(0, 0, tile.size.width, tile.size.height)];
        tile.contentView = g_dock;
    }
    g_dock.state = ns(state);
    g_dock.value = rounded;
    [tile display];
    return true;
}

PowerState power_state() {
    PowerState p;
    NSProcessInfo* info = [NSProcessInfo processInfo];
    if ([info respondsToSelector:@selector(isLowPowerModeEnabled)]) p.saver = info.lowPowerModeEnabled;
    CFTypeRef blob = IOPSCopyPowerSourcesInfo();
    if (!blob) return p;
    CFStringRef source = IOPSGetProvidingPowerSourceType(blob);
    p.onBattery = source && CFStringCompare(source, CFSTR(kIOPMBatteryPowerKey), 0) == kCFCompareEqualTo;
    CFArrayRef list = IOPSCopyPowerSourcesList(blob);
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        CFDictionaryRef d = IOPSGetPowerSourceDescription(blob, CFArrayGetValueAtIndex(list, i));
        if (!d || !CFEqual((CFStringRef)CFDictionaryGetValue(d, CFSTR(kIOPSTypeKey)), CFSTR(kIOPSInternalBatteryType))) continue;
        int now = 0, max = 0;
        CFNumberRef n = (CFNumberRef)CFDictionaryGetValue(d, CFSTR(kIOPSCurrentCapacityKey)), m = (CFNumberRef)CFDictionaryGetValue(d, CFSTR(kIOPSMaxCapacityKey));
        if (n && m && CFNumberGetValue(n, kCFNumberIntType, &now) && CFNumberGetValue(m, kCFNumberIntType, &max) && max > 0) p.percent = std::clamp(now * 100 / max, 0, 100);
        break;
    }
    if (list) CFRelease(list);
    CFRelease(blob);
    return p;
}

std::string bridge_transport() {
    return "  const H = window.webkit.messageHandlers;\n"
           "  const T = {\n"
           "    call: (m, p) => H.fb2k.postMessage(JSON.stringify({ method: m, params: p })).then((r) => JSON.parse(r)),\n"
           "    sub: (e, on) => H.fb2kSub.postMessage(JSON.stringify({ event: e, on })),\n"
           "    log: (level, text) => H.fb2kLog.postMessage(JSON.stringify({ level, text })),\n"
           "  };\n";
}

WebWindow* open_popup(const Call& c, const std::string& wid) {
    MacWebWindow* main = static_cast<MacWebWindow*>(find_window("main"));
    const std::string url = c.str("url");
    const bool frame = c.flag("frame", true), resizable = c.flag("resizable", true);
    const double k = main ? scale_of(main->window) : NSScreen.mainScreen.backingScaleFactor;
    const double width = c.number("width") > 0 ? c.number("width") / k : 800, height = c.number("height") > 0 ? c.number("height") / k : 600;
    NSWindowStyleMask mask = frame ? (NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable) : NSWindowStyleMaskBorderless;
    if (resizable) mask |= NSWindowStyleMaskResizable;
    NSWindow* win = new_window(NSMakeRect(0, 0, width, height), mask);
    win.title = ns(c.str("title", "foobar2000"));
    if (c.flag("transparent")) {
        win.opaque = NO;
        win.backgroundColor = NSColor.clearColor;
    }
    if (c.number("minWidth") > 0 || c.number("minHeight") > 0) win.contentMinSize = NSMakeSize(c.number("minWidth") / k, c.number("minHeight") / k);
    if (c.flag("alwaysOnTop")) win.level = NSFloatingWindowLevel;
    if (c.has("x") && c.has("y") && main) {
        const NSRect r = from_pixels(main->window, { c.number("x"), c.number("y"), width * k, height * k });
        [win setFrame:[win frameRectForContentRect:NSMakeRect(r.origin.x, r.origin.y, width, height)] display:NO];
    } else {
        [win center];
    }
    NSURL* target;
    if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("data:", 0) == 0) target = [NSURL URLWithString:ns(url)];
    else {
        const std::string page = url.empty() ? "index.html" : url;
        target = page_url(page + (page.find('?') == std::string::npos ? "?" : "&") + "windowId=" + wid);
    }
    MacWebWindow* w = add(std::make_unique<MacWebWindow>(wid, win, target));
    w->url = url;
    w->profile = c.str("profile", "legacy");
    [win makeKeyAndOrderFront:nil];
    return w;
}

void file_dialog(WebWindow* parent, const FileDialog& spec, std::function<void(std::vector<std::string>)> done) {
    NSSavePanel* panel;
    if (spec.kind == FileDialog::Kind::Save) {
        NSSavePanel* p = [NSSavePanel savePanel];
        p.nameFieldStringValue = ns(spec.defaultName);
        panel = p;
    } else {
        NSOpenPanel* p = [NSOpenPanel openPanel];
        p.canChooseFiles = spec.kind == FileDialog::Kind::Open;
        p.canChooseDirectories = spec.kind == FileDialog::Kind::Folder;
        p.canCreateDirectories = spec.kind == FileDialog::Kind::Folder;
        p.allowsMultipleSelection = spec.multiple;
        panel = p;
    }
    panel.title = ns(spec.title);
    panel.message = ns(spec.title);
    if (!spec.defaultPath.empty()) {
        BOOL dir = NO;
        NSString* d = ns(spec.defaultPath);
        if (![NSFileManager.defaultManager fileExistsAtPath:d isDirectory:&dir] || !dir) d = d.stringByDeletingLastPathComponent;
        panel.directoryURL = [NSURL fileURLWithPath:d isDirectory:YES];
    }
    NSMutableArray<UTType*>* types = [NSMutableArray new];
    bool any = false;
    for (const auto& ext : spec.extensions) {
        if (ext == "*") any = true;
        else if (UTType* t = [UTType typeWithFilenameExtension:ns(ext)]) [types addObject:t];
    }
    if (types.count && !any) panel.allowedContentTypes = types;
    auto finish = ^(NSModalResponse r) {
        std::vector<std::string> out;
        if (r == NSModalResponseOK) {
            if ([panel isKindOfClass:NSOpenPanel.class])
                for (NSURL* u in ((NSOpenPanel*)panel).URLs) out.push_back(u8(u.path));
            else if (panel.URL) out.push_back(u8(panel.URL.path));
        }
        done(out);
    };
    MacWebWindow* w = static_cast<MacWebWindow*>(parent);
    if (w && w->window.isVisible) [panel beginSheetModalForWindow:w->window completionHandler:finish];
    else finish([panel runModal]);
}

bool reveal_path(const std::string& path) {
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:ns(path)] ]];
    return true;
}

bool open_url(const std::string& url) {
    NSURL* u = [NSURL URLWithString:ns(url)];
    return u && [NSWorkspace.sharedWorkspace openURL:u];
}

Json spawn_process(const std::string& executable, const std::vector<std::string>& args, const std::string& cwd, long long waitMs) {
    NSString* exe = [ns(executable) stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@" \t\"'"]];
    NSFileManager* fm = NSFileManager.defaultManager;
    NSString* resolved = exe;
    if (![exe containsString:@"/"]) {
        resolved = nil;
        NSString* path = NSProcessInfo.processInfo.environment[@"PATH"] ?: @"/usr/bin:/bin:/usr/sbin:/sbin";
        for (NSString* dir in [[path stringByAppendingString:@":/opt/homebrew/bin:/usr/local/bin"] componentsSeparatedByString:@":"]) {
            NSString* cand = [dir stringByAppendingPathComponent:exe];
            if ([fm isExecutableFileAtPath:cand]) {
                resolved = cand;
                break;
            }
        }
    }
    if (!resolved || ![fm isExecutableFileAtPath:resolved]) fail("NOT_FOUND", u8(exe) + " was not found");
    NSTask* t = [NSTask new];
    t.executableURL = [NSURL fileURLWithPath:resolved];
    NSMutableArray* a = [NSMutableArray new];
    for (const auto& s : args) [a addObject:ns(s)];
    t.arguments = a;
    if (!cwd.empty()) t.currentDirectoryURL = [NSURL fileURLWithPath:ns(cwd)];
    NSError* err = nil;
    if (![t launchAndReturnError:&err]) fail("OPERATION_FAILED", u8(err.localizedDescription));
    if (waitMs > 0) {
        NSDate* until = [NSDate dateWithTimeIntervalSinceNow:waitMs / 1000.0];
        while (t.isRunning && until.timeIntervalSinceNow > 0) [NSThread sleepForTimeInterval:0.01];
        if (!t.isRunning) {
            if (t.terminationStatus != 0) fail("OPERATION_FAILED", "exited with " + std::to_string(t.terminationStatus));
            return Json::object().set("processId", (int)t.processIdentifier).set("exited", true).set("exitCode", (int)t.terminationStatus);
        }
    }
    return Json::object().set("processId", (int)t.processIdentifier);
}

int popup_menu(WebWindow* window, const jsp::Menu& menu) {
    MacWebWindow* w = static_cast<MacWebWindow*>(window);
    if (!w) {
        if (live().empty()) return 0;
        w = live().front().get();
    }
    const NSPoint inWindow = [w->window mouseLocationOutsideOfEventStream];
    return jsp::mac_popup_menu(w->view, [w->view convertPoint:inWindow fromView:nil], menu);
}

}

namespace {

class web_user_interface : public user_interface {
public:
    const char* get_name() override { return "Web UI (JS Panel)"; }
    fb2k::hwnd_t init(HookProc_t) override {
        m_window = create_main_window();
        return (__bridge void*)m_window;
    }
    void shutdown() override {
        shutdown_all();
        m_window = nil;
    }
    void activate() override {
        [NSApp activateIgnoringOtherApps:YES];
        if (m_window.isMiniaturized) [m_window deminiaturize:nil];
        [m_window makeKeyAndOrderFront:nil];
    }
    void hide() override { [m_window miniaturize:nil]; }
    bool is_visible() override { return m_window != nil && m_window.isVisible && !m_window.isMiniaturized; }
    GUID get_guid() override { return kWebUiGuid; }
    void override_statusbar_text(const char*) override {}
    void revert_statusbar_text() override {}
    void show_now_playing() override { activate(); }

private:
    NSWindow* m_window = nil;
};
service_factory_single_t<web_user_interface> g_webUi;

int g_panelSeq = 0;

}

@interface JspWebPanelHost : NSView
@property (nonatomic, assign) MacWebWindow* web;
@end

@implementation JspWebPanelHost
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        start();
        start_pages();
        auto w = std::make_unique<MacWebPanel>("panel-" + std::to_string(++g_panelSeq), self, page_url("index.html"));
        _web = add(std::move(w));
    }
    return self;
}
- (BOOL)isFlipped { return YES; }
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    if (_web) _web->window = self.window;
}
- (void)dealloc {
    if (_web) forget(_web);
}
@end

@interface JspWebPanelController : NSViewController
@end

@implementation JspWebPanelController
- (void)loadView { self.view = [[JspWebPanelHost alloc] initWithFrame:NSMakeRect(0, 0, 400, 300)]; }
@end

namespace {

class web_panel_element : public ui_element_mac {
public:
    service_ptr instantiate(service_ptr) override { return fb2k::wrapNSObject([JspWebPanelController new]); }
    bool match_name(const char* name) override { return name && (strcasecmp(name, kWebPanelName) == 0 || strcasecmp(name, "web_panel") == 0); }
    fb2k::stringRef get_name() override { return fb2k::makeString(kWebPanelName); }
    GUID get_guid() override { return kWebPanelGuid; }
};
FB2K_SERVICE_FACTORY(web_panel_element);

class web_initquit : public initquit {
public:
    void on_quit() override { shutdown_all(); }
};
FB2K_SERVICE_FACTORY(web_initquit);

}
