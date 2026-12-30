#import <Cocoa/Cocoa.h>
#include "../../core/prefs_store.h"
#include "../../core/diagnostics.h"
#include "../../core/log.h"
#include "../../core/platform.h"
#include "../../web/host.h"
#include "update/updater.h"
#include <memory>
#include <string>
#include <vector>

namespace {

namespace text = jsp::prefs_text;

NSString* ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
NSString* ns(const char* s) { return [NSString stringWithUTF8String:s] ?: @""; }
std::string utf8(NSString* s) { return s.UTF8String ? s.UTF8String : ""; }

void fill_popup(NSPopUpButton* p, const std::vector<std::string>& labels, int sel) {
    [p removeAllItems];
    for (const auto& l : labels) [p.menu addItem:[[NSMenuItem alloc] initWithTitle:ns(l) action:nil keyEquivalent:@""]];
    if (sel >= 0 && sel < p.numberOfItems) [p selectItemAtIndex:sel];
}

NSTextField* note(NSString* s) {
    NSTextField* n = [NSTextField wrappingLabelWithString:s];
    n.textColor = NSColor.secondaryLabelColor;
    n.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    n.preferredMaxLayoutWidth = 560;
    [n setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    return n;
}

NSStackView* column(NSArray<NSView*>* views) {
    NSStackView* s = [NSStackView stackViewWithViews:views];
    s.orientation = NSUserInterfaceLayoutOrientationVertical;
    s.alignment = NSLayoutAttributeLeading;
    s.spacing = 10;
    s.edgeInsets = NSEdgeInsetsMake(16, 16, 16, 16);
    return s;
}

NSStackView* row(NSArray<NSView*>* views) {
    NSStackView* s = [NSStackView stackViewWithViews:views];
    s.spacing = 8;
    return s;
}

}

@interface JsPanelPrefsController : NSViewController <NSTextViewDelegate, NSTabViewDelegate>
@end

@implementation JsPanelPrefsController {
    std::unique_ptr<jsp::PrefsModel> _model;
    NSButton* _hotReload;
    NSButton* _scaleDpi;
    NSButton* _navidrome;
    NSTextField* _fontFace;
    NSTextField* _fontSize;
    NSPopUpButton* _templatePopup;
    NSImageView* _preview;
    NSTextField* _previewNote;
    NSPopUpButton* _filePopup;
    NSTextView* _codeView;
    NSTextField* _codeStatus;
    NSButton* _mcpEnabled;
    NSTextField* _mcpStatus;
    NSTextField* _mcpToken;
    NSButton* _mcpEye;
    NSPopUpButton* _mcpClient;
    NSTextView* _mcpPreview;
    NSTextField* _mcpMessage;
    BOOL _mcpReveal;
    NSButton* _verbose;
    NSTextField* _diagStatus;
    NSTextField* _logPath;
}

- (void)loadView {
    _model = std::make_unique<jsp::PrefsModel>(jsp::prefs_backend());
    _model->load();

    NSTabView* tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(0, 0, 660, 460)];
    NSArray<NSView*>* pages = @[ [self generalTab], [self webTab], [self codeTab], [self mcpTab], [self diagnosticsTab] ];
    for (NSUInteger i = 0; i < pages.count; ++i) {
        NSTabViewItem* item = [[NSTabViewItem alloc] initWithIdentifier:@(i)];
        item.label = ns(text::kTabs[i]);
        item.view = pages[i];
        [tabs addTabViewItem:item];
    }
    tabs.delegate = self;
    NSTextField* credit = [NSTextField labelWithString:[NSString stringWithFormat:@"%@\n%@\n%@", ns(text::kAuthor), ns(text::version_line(jsp::component_version())), ns(text::kSourceUrl)]];
    credit.textColor = NSColor.tertiaryLabelColor;
    credit.font = [NSFont systemFontOfSize:10];
    credit.selectable = YES;

    NSView* root = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 660, 500)];
    for (NSView* v in @[ tabs, credit ]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [root addSubview:v];
    }
    [NSLayoutConstraint activateConstraints:@[
        [tabs.topAnchor constraintEqualToAnchor:root.topAnchor constant:14],
        [tabs.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:12],
        [tabs.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-12],
        [credit.topAnchor constraintEqualToAnchor:tabs.bottomAnchor constant:6],
        [credit.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:16],
        [credit.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-8],
    ]];
    self.view = root;
    [self refresh];
}

- (NSView*)generalTab {
    _hotReload = [NSButton checkboxWithTitle:ns(text::kHotReload) target:self action:@selector(settingChanged:)];
    _scaleDpi = [NSButton checkboxWithTitle:ns(text::kScaleDpi) target:self action:@selector(settingChanged:)];
    _navidrome = [NSButton checkboxWithTitle:ns(text::kNavidrome) target:self action:@selector(settingChanged:)];
    _fontFace = [NSTextField textFieldWithString:@""];
    _fontFace.target = self;
    _fontFace.action = @selector(fontChanged:);
    [_fontFace.widthAnchor constraintEqualToConstant:200].active = YES;
    _fontSize = [NSTextField textFieldWithString:@""];
    _fontSize.target = self;
    _fontSize.action = @selector(fontChanged:);
    [_fontSize.widthAnchor constraintEqualToConstant:50].active = YES;
    NSView* fontRow = row(@[ [NSTextField labelWithString:ns(text::kFont)], _fontFace, [NSTextField labelWithString:ns(text::kFontSize)], _fontSize ]);
    return column(@[ _hotReload, note(ns(text::kHotReloadNote)), _scaleDpi, note(ns(text::kScaleDpiNote)), _navidrome,
                     note(ns(text::kNavidromeNote)), fontRow, note(ns(text::kFontNote)) ]);
}

- (NSView*)webTab {
    _templatePopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _templatePopup.target = self;
    _templatePopup.action = @selector(templateChanged:);
    NSButton* other = [NSButton buttonWithTitle:ns(text::kBrowse) target:self action:@selector(chooseTemplate:)];
    NSButton* install = [NSButton buttonWithTitle:ns(text::kInstall) target:self action:@selector(installTemplate:)];
    NSButton* open = [NSButton buttonWithTitle:ns(text::kOpenFolder) target:self action:@selector(openTemplateFolder:)];
    _preview = [NSImageView imageViewWithImage:[NSImage new]];
    _preview.imageScaling = NSImageScaleProportionallyUpOrDown;
    _preview.wantsLayer = YES;
    _preview.layer.backgroundColor = [NSColor colorWithWhite:0.12 alpha:1].CGColor;
    [_preview.widthAnchor constraintEqualToConstant:400].active = YES;
    [_preview.heightAnchor constraintEqualToConstant:250].active = YES;
    _previewNote = note(ns(text::kNoPreview));
    return column(@[ row(@[ [NSTextField labelWithString:ns(text::kTemplate)], _templatePopup ]), row(@[ other, install, open ]),
                     note(ns(text::kTemplateNote)), _preview, _previewNote ]);
}

- (void)refreshPreview {
    const std::string path = _model->preview_image();
    NSImage* image = path.empty() ? nil : [[NSImage alloc] initWithContentsOfFile:ns(path)];
    _preview.image = image ?: [NSImage new];
    _previewNote.hidden = image != nil;
}

- (void)tabView:(NSTabView*)tabs didSelectTabViewItem:(NSTabViewItem*)item {
    if ([item.identifier isEqual:@1]) [self refreshPreview];
}

- (NSView*)codeTab {
    _filePopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _filePopup.target = self;
    _filePopup.action = @selector(fileChanged:);
    [_filePopup setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSScrollView* scroll = [NSTextView scrollableTextView];
    _codeView = (NSTextView*)scroll.documentView;
    _codeView.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    _codeView.automaticQuoteSubstitutionEnabled = NO;
    _codeView.automaticDashSubstitutionEnabled = NO;
    _codeView.automaticTextReplacementEnabled = NO;
    _codeView.automaticSpellingCorrectionEnabled = NO;
    _codeView.continuousSpellCheckingEnabled = NO;
    _codeView.richText = NO;
    _codeView.allowsUndo = YES;
    _codeView.delegate = self;
    [scroll.heightAnchor constraintGreaterThanOrEqualToConstant:280].active = YES;
    [scroll.widthAnchor constraintGreaterThanOrEqualToConstant:600].active = YES;
    NSButton* save = [NSButton buttonWithTitle:ns(text::kSave) target:self action:@selector(saveCode:)];
    save.keyEquivalent = @"s";
    save.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    NSButton* revert = [NSButton buttonWithTitle:ns(text::kRevert) target:self action:@selector(revertCode:)];
    _codeStatus = note(@"");
    _codeStatus.selectable = YES;
    save.toolTip = ns(text::kCodeNote);
    NSStackView* page = column(@[ row(@[ [NSTextField labelWithString:ns(text::kFile)], _filePopup ]), scroll, row(@[ save, revert, _codeStatus ]) ]);
    [scroll.widthAnchor constraintEqualToAnchor:page.widthAnchor constant:-32].active = YES;
    [_filePopup.widthAnchor constraintLessThanOrEqualToConstant:520].active = YES;
    return page;
}

- (NSView*)mcpTab {
    _mcpEnabled = [NSButton checkboxWithTitle:ns(text::kMcpEnabled) target:self action:@selector(settingChanged:)];
    _mcpStatus = [NSTextField labelWithString:@""];
    _mcpStatus.selectable = YES;
    _mcpToken = [NSTextField labelWithString:@""];
    _mcpToken.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    _mcpToken.selectable = YES;
    _mcpEye = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"eye" accessibilityDescription:ns(text::kMcpShowToken)]
                                 target:self
                                 action:@selector(toggleToken:)];
    _mcpEye.toolTip = ns(text::kMcpShowToken);
    NSButton* newToken = [NSButton buttonWithTitle:ns(text::kMcpNewToken) target:self action:@selector(newToken:)];
    _mcpClient = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _mcpClient.target = self;
    _mcpClient.action = @selector(clientChanged:);
    NSButton* copy = [NSButton buttonWithTitle:ns(text::kMcpCopy) target:self action:@selector(copyCommand:)];
    NSScrollView* scroll = [NSTextView scrollableTextView];
    _mcpPreview = (NSTextView*)scroll.documentView;
    _mcpPreview.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    _mcpPreview.editable = NO;
    _mcpPreview.richText = NO;
    [scroll.heightAnchor constraintEqualToConstant:96].active = YES;
    [scroll.widthAnchor constraintGreaterThanOrEqualToConstant:600].active = YES;
    _mcpMessage = note(@"");
    NSGridView* grid = [NSGridView gridViewWithViews:@[
        @[ [NSTextField labelWithString:ns(text::kMcpStatus)], _mcpStatus ],
        @[ [NSTextField labelWithString:ns(text::kMcpToken)], row(@[ _mcpToken, _mcpEye, newToken ]) ],
        @[ [NSTextField labelWithString:ns(text::kMcpClient)], row(@[ _mcpClient, copy ]) ],
    ]];
    grid.rowSpacing = 8;
    grid.columnSpacing = 8;
    [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
    for (NSInteger r = 0; r < grid.numberOfRows; ++r) [grid rowAtIndex:r].yPlacement = NSGridCellPlacementCenter;
    return column(@[ _mcpEnabled, note(ns(text::kMcpNote)), grid, scroll, _mcpMessage ]);
}

- (void)refreshMcp {
    _mcpEnabled.state = _model->pending().mcpEnabled ? NSControlStateValueOn : NSControlStateValueOff;
    _mcpStatus.stringValue = ns(_model->mcp_status());
    _mcpToken.stringValue = ns(_model->mcp_token(_mcpReveal));
    _mcpEye.image = [NSImage imageWithSystemSymbolName:_mcpReveal ? @"eye.slash" : @"eye"
                              accessibilityDescription:ns(_mcpReveal ? text::kMcpHideToken : text::kMcpShowToken)];
    _mcpEye.toolTip = ns(_mcpReveal ? text::kMcpHideToken : text::kMcpShowToken);
    fill_popup(_mcpClient, _model->mcp_client_labels(), _model->mcp_client());
    _mcpPreview.string = ns(_model->mcp_command(_mcpReveal));
}

- (void)toggleToken:(id)sender {
    _mcpReveal = !_mcpReveal;
    [self refreshMcp];
}

- (void)newToken:(id)sender {
    _model->mcp_new_token();
    _mcpMessage.stringValue = @"";
    [self refreshMcp];
}

- (void)clientChanged:(id)sender {
    _model->set_mcp_client((int)_mcpClient.indexOfSelectedItem);
    _mcpMessage.stringValue = @"";
    [self refreshMcp];
}

- (void)copyCommand:(id)sender {
    const bool ok = jsp::ui::copy_to_clipboard(_model->mcp_command(true));
    _mcpMessage.stringValue = ns(!ok ? text::kCopyFailed : _model->pending().mcpEnabled ? text::kMcpCopied : text::kMcpOff);
}

- (NSView*)diagnosticsTab {
    _verbose = [NSButton checkboxWithTitle:ns(text::kVerbose) target:self action:@selector(settingChanged:)];
    NSButton* copy = [NSButton buttonWithTitle:ns(text::kCopyDiagnostics) target:self action:@selector(copyDiagnostics:)];
    NSButton* show = [NSButton buttonWithTitle:ns(text::kShowLog) target:self action:@selector(showLog:)];
    NSButton* report = [NSButton buttonWithTitle:ns(text::kReportIssue) target:self action:@selector(reportIssue:)];
    NSButton* updates = [NSButton buttonWithTitle:ns(text::kCheckUpdates) target:self action:@selector(checkUpdates:)];
    _diagStatus = note(@"");
    _logPath = note(@"");
    _logPath.selectable = YES;
    return column(@[ note(ns(text::kDiagNote)), _verbose, note(ns(text::kVerboseNote)), row(@[ copy, show, report ]), updates, _diagStatus, _logPath ]);
}

- (void)refresh {
    const jsp::PrefsSettings& s = _model->pending();
    _hotReload.state = s.hotReload ? NSControlStateValueOn : NSControlStateValueOff;
    _scaleDpi.state = s.scaleDpi ? NSControlStateValueOn : NSControlStateValueOff;
    _navidrome.state = s.navidromeLibrary ? NSControlStateValueOn : NSControlStateValueOff;
    _fontFace.stringValue = ns(s.fontFace);
    _fontSize.stringValue = ns(_model->font_size_text());
    _fontFace.placeholderString = ns(_model->default_font_face());
    _fontSize.placeholderString = ns(_model->default_font_size());
    _verbose.state = s.verbose ? NSControlStateValueOn : NSControlStateValueOff;
    fill_popup(_templatePopup, _model->template_labels(), _model->template_index());
    [self refreshPreview];
    const std::string log = _model->log_path();
    _logPath.stringValue = ns(std::string(text::kLogFile) + " " + (log.empty() ? text::kNoLog : log));
    [self refreshCode];
    [self refreshMcp];
}

- (void)refreshCode {
    fill_popup(_filePopup, _model->file_labels(), _model->file_index());
    _filePopup.enabled = _model->file_index() >= 0;
    _codeView.editable = _model->file_index() >= 0;
    _codeView.string = ns(_model->code());
    [_codeView.undoManager removeAllActions];
    _codeStatus.stringValue = ns(_model->code_status());
}

- (void)settingChanged:(id)sender {
    _model->set_hot_reload(_hotReload.state == NSControlStateValueOn);
    _model->set_scale_dpi(_scaleDpi.state == NSControlStateValueOn);
    _model->set_navidrome_library(_navidrome.state == NSControlStateValueOn);
    _model->set_verbose(_verbose.state == NSControlStateValueOn);
    _model->set_mcp_enabled(_mcpEnabled.state == NSControlStateValueOn);
    _model->apply();
    [self refreshMcp];
}

- (void)fontChanged:(id)sender {
    _model->set_font(_fontFace.stringValue.UTF8String ?: "", _fontSize.stringValue.UTF8String ?: "");
    _model->apply();
}

- (void)templateChanged:(id)sender {
    _model->set_template_index((int)_templatePopup.indexOfSelectedItem);
    _model->apply();
    [self refresh];
}

- (void)templatesChanged {
    _model->templates_changed();
    [self refresh];
}

- (void)chooseTemplate:(id)sender {
    __weak JsPanelPrefsController* weak = self;
    jsp::web::choose_template([weak] { [weak templatesChanged]; });
}

- (void)installTemplate:(id)sender {
    __weak JsPanelPrefsController* weak = self;
    jsp::web::import_template([weak] { [weak templatesChanged]; });
}

- (void)openTemplateFolder:(id)sender {
    const std::string dir = _model->template_folder();
    jsp::web::reveal_path(dir.empty() ? jsp::web::templates_dir() : dir);
}

- (void)fileChanged:(id)sender {
    _model->select_file((int)_filePopup.indexOfSelectedItem);
    _codeView.string = ns(_model->code());
    [_codeView.undoManager removeAllActions];
    _codeStatus.stringValue = ns(_model->code_status());
}

- (void)textDidChange:(NSNotification*)n {
    _model->set_code(utf8(_codeView.string));
}

- (void)saveCode:(id)sender {
    _model->set_code(utf8(_codeView.string));
    _model->save_code();
    _codeStatus.stringValue = ns(_model->code_status());
}

- (void)revertCode:(id)sender {
    _model->revert_code();
    _codeView.string = ns(_model->code());
    _codeStatus.stringValue = ns(_model->code_status());
}

- (void)viewDidAppear {
    [super viewDidAppear];
    if (!self.view.window) return;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(windowWillClose:) name:NSWindowWillCloseNotification object:self.view.window];
}

- (void)viewWillDisappear {
    [super viewWillDisappear];
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:nil];
    [self confirmUnsaved:"page left"];
}

- (void)windowWillClose:(NSNotification*)n {
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:nil];
    [self confirmUnsaved:"window closed"];
}

- (void)confirmUnsaved:(const char*)why {
    if (!_model || !_model->changed()) return;
    jsp::log::info("prefs", std::string("unsaved code edits, ") + why);
    NSAlert* a = [NSAlert new];
    a.messageText = @"Save the files you edited in JS Panel's Code tab?";
    [a addButtonWithTitle:@"Save"];
    [a addButtonWithTitle:@"Discard"];
    if ([a runModal] != NSAlertFirstButtonReturn) {
        _model->discard_code();
        return;
    }
    const std::string err = _model->apply();
    if (err.empty()) return;
    NSAlert* e = [NSAlert new];
    e.messageText = ns(err);
    [e runModal];
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
}

- (void)copyDiagnostics:(id)sender {
    const bool ok = jsp::ui::copy_to_clipboard(_model->diagnostics());
    _diagStatus.stringValue = ns(ok ? text::kCopied : text::kCopyFailed);
}

- (void)showLog:(id)sender {
    const std::string log = _model->log_path();
    if (!log.empty()) jsp::web::reveal_path(log);
}

- (void)reportIssue:(id)sender { jsp::web::open_url(jsp::new_issue_url()); }
- (void)checkUpdates:(id)sender { pui::update::check_now(true); }

@end

namespace {

class JsPanelPrefsPage : public preferences_page {
public:
    service_ptr instantiate() override { return fb2k::wrapNSObject([JsPanelPrefsController new]); }
    const char* get_name() override { return "JS Panel"; }
    GUID get_guid() override { return jsp::prefs_page_guid(); }
    GUID get_parent_guid() override { return preferences_page::guid_display; }
};

FB2K_SERVICE_FACTORY(JsPanelPrefsPage);

}
