#include "win_sdk.h"
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <wrl/event.h>

#include "../../core/log.h"
#include "../../core/platform.h"
#include "../../core/windowless.h"
#include "../../web/host.h"

#include <algorithm>
#include <map>
#include <memory>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using namespace jsp::web;
using WebRect = jsp::web::Rect;

namespace {

std::wstring widen(const std::string& s) { return std::wstring(pfc::stringcvt::string_wide_from_utf8(s.c_str())); }
std::string narrow(const wchar_t* s) { return std::string(pfc::stringcvt::string_utf8_from_wide(s ? s : L"")); }

std::string hresult(HRESULT hr) { return "0x" + std::string(pfc::format_hex((t_uint32)hr, 8).get_ptr()); }

std::string take(LPWSTR s) {
    std::string out = narrow(s);
    CoTaskMemFree(s);
    return out;
}

constexpr GUID kWebUiGuid = { 0x8A3F5C21, 0x6D4E, 0x4B97, { 0xA1, 0x0C, 0x3E, 0x72, 0xD9, 0x58, 0x46, 0xB3 } };
constexpr GUID kPlacementGuid = { 0x4C1E7B39, 0x92A6, 0x4F0D, { 0x8E, 0x53, 0x17, 0xB4, 0x6A, 0x2D, 0xC9, 0x81 } };
constexpr wchar_t kClass[] = L"JspWebUI";
constexpr char kSite[] = "https://foo-ui-webview2.local";
constexpr char kOrigin[] = "https://foo-ui-webview2.local/";
constexpr char kMigrateUrl[] = "webui://app/__jsp_migrate.html";

cfg_struct_t<WINDOWPLACEMENT> g_placement(kPlacementGuid, WINDOWPLACEMENT{});
user_interface::HookProc_t g_hook = nullptr;
ComPtr<ICoreWebView2Environment> g_env;
bool g_envFailed = false, g_envStarted = false;
fb2k::objRef g_migrateWait;
std::vector<std::function<void()>> g_envWaiting;

class WinWebWindow;
std::vector<std::unique_ptr<WinWebWindow>>& live() {
    static std::vector<std::unique_ptr<WinWebWindow>> w;
    return w;
}

LRESULT CALLBACK wnd_proc(HWND, UINT, WPARAM, LPARAM);

void register_class() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc{ sizeof wc };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = core_api::get_my_instance();
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
}

bool on_wine() {
    static const bool wine = !jsp::ui::wine_version().empty();
    return wine;
}

double dpi_scale(HWND h) { return GetDpiForWindow(h) / 96.0; }

std::wstring page_url(const std::string& page) {
    std::string p = page.empty() ? "index.html" : page;
    while (!p.empty() && (p[0] == '/' || p[0] == '.')) p.erase(0, 1);
    return widen(kOrigin + p);
}

void with_env(std::function<void()> fn) {
    if (g_env) return fn();
    if (g_envFailed) return;
    g_envWaiting.push_back(std::move(fn));
    if (g_envStarted) return;
    g_envStarted = true;
    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    if (on_wine()) options->put_AdditionalBrowserArguments(L"--in-process-gpu --ui-disable-partial-swap");
    ComPtr<ICoreWebView2EnvironmentOptions4> o4;
    if (SUCCEEDED(options.As(&o4))) {
        const wchar_t* origins[] = { L"webui://app", L"https://foo-ui-webview2.local" };
        auto app = Microsoft::WRL::Make<CoreWebView2CustomSchemeRegistration>(L"webui");
        app->put_TreatAsSecure(TRUE);
        app->put_HasAuthorityComponent(TRUE);
        auto art = Microsoft::WRL::Make<CoreWebView2CustomSchemeRegistration>(L"fb2k");
        art->put_TreatAsSecure(TRUE);
        art->put_HasAuthorityComponent(TRUE);
        art->SetAllowedOrigins(2, origins);
        ICoreWebView2CustomSchemeRegistration* schemes[] = { app.Get(), art.Get() };
        o4->SetCustomSchemeRegistrations(2, schemes);
    }
    const std::wstring data = widen(profile_dir() + "foo_js_panel\\webview2");
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, data.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(result) || !env) {
                g_envFailed = true;
                jsp::log::error("web", "WebView2 is not available (" + hresult(result) + ")");
                g_envWaiting.clear();
                for (HWND h = FindWindowExW(nullptr, nullptr, kClass, nullptr); h; h = FindWindowExW(nullptr, h, kClass, nullptr)) InvalidateRect(h, nullptr, TRUE);
                return S_OK;
            }
            g_env = env;
            LPWSTR version = nullptr;
            if (SUCCEEDED(env->get_BrowserVersionString(&version))) jsp::log::info("web", "WebView2 runtime " + take(version));
            auto waiting = std::move(g_envWaiting);
            for (auto& f : waiting) f();
            return S_OK;
        }).Get());
    if (FAILED(hr)) {
        g_envFailed = true;
        g_envWaiting.clear();
        jsp::log::error("web", "WebView2 is not available (" + hresult(hr) + ")");
    }
}

struct PendingResource {
    ComPtr<ICoreWebView2WebResourceRequestedEventArgs> args;
    ComPtr<ICoreWebView2Deferral> deferral;
};
std::map<int, PendingResource>& resources() {
    static std::map<int, PendingResource> m;
    return m;
}

void finish_resource(int id, Response r) {
    auto it = resources().find(id);
    if (it == resources().end()) return;
    PendingResource p = std::move(it->second);
    resources().erase(it);
    if (!g_env) return;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(r.body.data()), (UINT)r.body.size()));
    std::string headers = "Content-Type: " + r.mime + "\r\nAccess-Control-Allow-Origin: *\r\nCache-Control: " + r.cache;
    if (!r.etag.empty()) headers += "\r\nETag: " + r.etag;
    const char* reason = r.status == 200 ? "OK" : r.status == 304 ? "Not Modified" : r.status == 404 ? "Not Found" : r.status == 403 ? "Forbidden" : "Error";
    ComPtr<ICoreWebView2WebResourceResponse> resp;
    if (SUCCEEDED(g_env->CreateWebResourceResponse(stream.Get(), r.status, widen(reason).c_str(), widen(headers).c_str(), &resp))) p.args->put_Response(resp.Get());
    p.deferral->Complete();
}

class WinWebWindow : public WebWindow {
public:
    HWND hwnd = nullptr;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    std::wstring startUrl;
    std::vector<std::string> queued;
    std::vector<std::string> dropPaths;
    std::string dropSession;
    double zoomFactor = 1;
    std::wstring restoreScript;
    bool nonClient = false, pageFullscreen = false;
    LONG_PTR savedStyle = 0;
    WINDOWPLACEMENT savedPlacement{ sizeof(WINDOWPLACEMENT) };
    int minW = 0, minH = 0;
    COLORREF background = RGB(18, 18, 18);
    bool backdrop = false;

    WinWebWindow(std::string wid, HWND h, std::wstring url) : hwnd(h), startUrl(std::move(url)) {
        id = std::move(wid);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }

    void start() {
        with_env([me = id] {
            for (auto& w : live())
                if (w->id == me) w->create_controller();
        });
    }

    void create_controller() {
        const std::string me = id;
        const HRESULT hr = g_env->CreateCoreWebView2Controller(hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([me](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
            WinWebWindow* w = nullptr;
            for (auto& x : live())
                if (x->id == me) w = x.get();
            if (!w) return S_OK;
            if (FAILED(hr) || !c) {
                jsp::log::error("web", "[" + me + "] the WebView2 controller could not be created (" + hresult(hr) + ")");
                return S_OK;
            }
            w->ready(c);
            jsp::log::info("web", "[" + me + "] WebView2 ready");
            return S_OK;
        }).Get());
        if (FAILED(hr)) jsp::log::error("web", "[" + me + "] the WebView2 controller could not be created (" + hresult(hr) + ")");
    }

    void ready(ICoreWebView2Controller* c) {
        controller = c;
        controller->get_CoreWebView2(&view);
        ComPtr<ICoreWebView2Settings> s;
        view->get_Settings(&s);
        s->put_IsStatusBarEnabled(FALSE);
        s->put_IsZoomControlEnabled(FALSE);
        s->put_AreDevToolsEnabled(TRUE);
        ComPtr<ICoreWebView2Settings9> s9;
        if (SUCCEEDED(s.As(&s9)) && SUCCEEDED(s9->put_IsNonClientRegionSupportEnabled(TRUE))) nonClient = true;
        ComPtr<ICoreWebView2Controller2> c2;
        if (SUCCEEDED(controller.As(&c2))) c2->put_DefaultBackgroundColor(web_background());
        const std::string js = "if (window === window.top) " +
                               bridge_script(platform_name(), bridge_transport(), template_wants_gf() ? gf_info(id) : Json());
        view->AddScriptToExecuteOnDocumentCreated(widen(js).c_str(), nullptr);
        view->AddWebResourceRequestedFilter(L"https://foo-ui-webview2.local/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        view->AddWebResourceRequestedFilter(L"webui://*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        view->AddWebResourceRequestedFilter(L"fb2k://*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        EventRegistrationToken t;
        view->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* a) -> HRESULT {
            static int seq = 0;
            ComPtr<ICoreWebView2WebResourceRequest> req;
            a->get_Request(&req);
            LPWSTR uri = nullptr;
            req->get_Uri(&uri);
            std::string etag;
            ComPtr<ICoreWebView2HttpRequestHeaders> h;
            LPWSTR inm = nullptr;
            if (SUCCEEDED(req->get_Headers(&h)) && SUCCEEDED(h->GetHeader(L"If-None-Match", &inm)) && inm) etag = take(inm);
            const int rid = ++seq;
            PendingResource& p = resources()[rid];
            p.args = a;
            a->GetDeferral(&p.deferral);
            const std::string u = take(uri);
            if (u.rfind("webui://", 0) == 0 && url_path(u) == kMigratePage) {
                Response r;
                r.mime = "text/html; charset=utf-8";
                r.cache = "no-store";
                r.body = migrate_page("window.chrome.webview.postMessage({ jspMigrate: s });");
                finish_resource(rid, std::move(r));
                return S_OK;
            }
            serve(u, etag, [rid](Response r) { fb2k::inMainThread([rid, r = std::move(r)]() mutable { finish_resource(rid, std::move(r)); }); });
            return S_OK;
        }).Get(), &t);
        view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>([this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
            message(a);
            return S_OK;
        }).Get(), &t);
        view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
            LPWSTR uri = nullptr;
            a->get_Uri(&uri);
            const std::string u = take(uri);
            const std::string scheme = lower(u.substr(0, u.find(':')));
            const bool external = (scheme == "http" || scheme == "https") && u.rfind(kOrigin, 0) != 0;
            const bool webPopup = !main && url.rfind("http", 0) == 0;
            if ((external && !webPopup) || scheme == "mailto" || scheme == "tel") {
                open_url(u);
                a->put_Cancel(TRUE);
            }
            return S_OK;
        }).Get(), &t);
        view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
            LPWSTR uri = nullptr;
            if (SUCCEEDED(a->get_Uri(&uri))) open_url(take(uri));
            a->put_Handled(TRUE);
            return S_OK;
        }).Get(), &t);
        view->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* a) -> HRESULT {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind;
            a->get_ProcessFailedKind(&kind);
            const bool recovers = kind == COREWEBVIEW2_PROCESS_FAILED_KIND_GPU_PROCESS_EXITED || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_UTILITY_PROCESS_EXITED ||
                                  kind == COREWEBVIEW2_PROCESS_FAILED_KIND_SANDBOX_HELPER_PROCESS_EXITED;
            jsp::log::warn("web", "the page's WebView2 process ended (" + std::to_string((int)kind) + (recovers ? "); WebView2 restarts it" : "); reloading"));
            if (recovers) return S_OK;
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) {
                controller.Reset();
                view.Reset();
                create_controller();
            } else {
                reload();
            }
            return S_OK;
        }).Get(), &t);
        view->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([me = id](ICoreWebView2* v, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT {
            BOOL ok = FALSE;
            a->get_IsSuccess(&ok);
            if (ok) {
                for (auto& x : live())
                    if (x->id == me) x->restored();
                page_loaded(me);
            }
            if (!ok) {
                COREWEBVIEW2_WEB_ERROR_STATUS status;
                a->get_WebErrorStatus(&status);
                LPWSTR uri = nullptr;
                v->get_Source(&uri);
                jsp::log::warn("web", "[" + me + "] " + take(uri) + " didn't load (WebView2 error " + std::to_string((int)status) + ")");
            }
            return S_OK;
        }).Get(), &t);
        controller->put_ZoomFactor(zoomFactor);
        fit();
        controller->put_IsVisible(TRUE);
        view->Navigate(startUrl.c_str());
        for (const auto& js : std::exchange(queued, {})) view->ExecuteScript(widen(js).c_str(), nullptr);
        if (GetFocus() == hwnd) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }

    void message(ICoreWebView2WebMessageReceivedEventArgs* a) {
        LPWSTR src = nullptr;
        a->get_Source(&src);
        const std::string source = take(src);
        LPWSTR raw = nullptr;
        if (FAILED(a->get_WebMessageAsJson(&raw))) return;
        Json body;
        if (!Json::parse(take(raw), body) || !body.is_object()) return;
        if (source == kMigrateUrl) {
            Json items;
            if (main && !origin_migrated() && body["jspMigrate"].is_string() && Json::parse(body["jspMigrate"].as_string(), items) && items.is_object()) migrate(items);
            return;
        }
        if (source.rfind(kOrigin, 0) != 0) return;
        if (body["log"].is_string()) return log_page(id, body["log"].as_string(), body["text"].as_string());
        if (body["sub"].is_string()) return subscribe(this, body["sub"].as_string(), body["on"].as_bool());
        if (body["drop"].is_string()) return record_drop(a, body["drop"].as_string());
        if (!body["method"].is_string()) return;
        const Json rid = body["id"];
        const std::string me = id;
        dispatch(body["method"].as_string(), body["params"], id, [me, rid](Json r) {
            auto send = [me, rid, r = std::move(r)] {
                WinWebWindow* w = nullptr;
                for (auto& x : live())
                    if (x->id == me) w = x.get();
                if (w && w->view) w->view->PostWebMessageAsJson(widen(Json::object().set("__jspReply", rid).set("result", r).dump()).c_str());
            };
            if (core_api::is_main_thread()) send();
            else fb2k::inMainThread(std::move(send));
        });
    }

    void record_drop(ICoreWebView2WebMessageReceivedEventArgs* a, const std::string& session) {
        dropPaths.clear();
        dropSession = session;
        ComPtr<ICoreWebView2WebMessageReceivedEventArgs2> a2;
        ComPtr<ICoreWebView2ObjectCollectionView> items;
        if (SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&a2))) && SUCCEEDED(a2->get_AdditionalObjects(&items)) && items) {
            UINT32 n = 0;
            items->get_Count(&n);
            for (UINT32 i = 0; i < n; ++i) {
                ComPtr<IUnknown> o;
                ComPtr<ICoreWebView2File> f;
                LPWSTR path = nullptr;
                if (SUCCEEDED(items->GetValueAtIndex(i, &o)) && SUCCEEDED(o.As(&f)) && SUCCEEDED(f->get_Path(&path))) dropPaths.push_back(take(path));
            }
        }
        if (!dropPaths.empty() && subscribed("window.filesDropped")) {
            Json paths = Json::array();
            for (const auto& p : dropPaths) paths.push(p);
            emit_to(id, "window.filesDropped", Json::object().set("paths", paths));
        }
    }

    void migrate(const Json& items) {
        g_migrateWait.release();
        mark_origin_migrated(items.keys().size(), kSite);
        if (items.keys().empty()) {
            view->Navigate(page_url("index.html").c_str());
            return;
        }
        const std::string me = id;
        view->AddScriptToExecuteOnDocumentCreated(widen(restore_script(items, kSite)).c_str(),
            Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>([me](HRESULT, LPCWSTR scriptId) -> HRESULT {
                for (auto& x : live())
                    if (x->id == me && x->view) {
                        x->restoreScript = scriptId ? scriptId : L"";
                        x->view->Navigate(page_url("index.html").c_str());
                    }
                return S_OK;
            }).Get());
    }

    void restored() {
        if (restoreScript.empty() || !view) return;
        LPWSTR src = nullptr;
        if (FAILED(view->get_Source(&src)) || take(src).rfind(kOrigin, 0) != 0) return;
        view->RemoveScriptToExecuteOnDocumentCreated(restoreScript.c_str());
        restoreScript.clear();
    }

    void fit() {
        if (!controller) return;
        RECT r;
        GetClientRect(hwnd, &r);
        controller->put_Bounds(r);
    }

    void run_script(const std::string& js) override {
        if (view) view->ExecuteScript(widen(js).c_str(), nullptr);
        else queued.push_back(js);
    }

    WindowState state() override {
        WindowState s;
        RECT r;
        GetWindowRect(hwnd, &r);
        s.fullscreen = pageFullscreen;
        s.minimized = IsIconic(hwnd) != 0;
        s.maximized = !s.fullscreen && IsZoomed(hwnd);
        s.focused = GetForegroundWindow() == hwnd;
        s.topmost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        s.bounds = { (double)r.left, (double)r.top, (double)(r.right - r.left), (double)(r.bottom - r.top) };
        return s;
    }

    void set_bounds(const WebRect& px) override {
        if (IsZoomed(hwnd) || IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetWindowPos(hwnd, nullptr, (int)px.x, (int)px.y, (int)px.w, (int)px.h, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    WebRect set_min_size(double w, double h) override {
        minW = (int)w;
        minH = (int)h;
        RECT c;
        GetClientRect(hwnd, &c);
        if (c.right < minW || c.bottom < minH) {
            RECT r;
            GetWindowRect(hwnd, &r);
            SetWindowPos(hwnd, nullptr, 0, 0, (r.right - r.left) + std::max(0, minW - (int)c.right), (r.bottom - r.top) + std::max(0, minH - (int)c.bottom),
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return { 0, 0, (double)minW, (double)minH };
    }

    void set_frameless(bool on) override {
        frameless = on;
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void minimize() override {
        if (main && tray_state().hideOnMinimize) hide_main_window();
        else ShowWindow(hwnd, SW_MINIMIZE);
    }
    void maximize() override {
        if (pageFullscreen) set_fullscreen(false);
        ShowWindow(hwnd, SW_MAXIMIZE);
    }
    void restore() override {
        if (pageFullscreen) set_fullscreen(false);
        else ShowWindow(hwnd, SW_RESTORE);
    }
    void close() override { PostMessageW(hwnd, WM_CLOSE, 0, 0); }
    void focus() override {
        if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOW);
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
    }
    void set_title(const std::string& t) override { SetWindowTextW(hwnd, widen(t).c_str()); }
    std::string title() override {
        wchar_t buf[512] = {};
        GetWindowTextW(hwnd, buf, (int)std::size(buf));
        return narrow(buf);
    }
    void start_drag() override {
        if (!(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000)) return;
        POINT p;
        GetCursorPos(&p);
        ReleaseCapture();
        PostMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(p.x, p.y));
    }
    void titlebar_double_click() override { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); }

    void set_fullscreen(bool on) override {
        if (on == pageFullscreen) return emit_window_state(this);
        pageFullscreen = on;
        if (on) {
            savedStyle = GetWindowLongPtrW(hwnd, GWL_STYLE);
            GetWindowPlacement(hwnd, &savedPlacement);
            MONITORINFO mi{ sizeof mi };
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
            SetWindowLongPtrW(hwnd, GWL_STYLE, savedStyle & ~(WS_CAPTION | WS_THICKFRAME));
            SetWindowPos(hwnd, nullptr, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOZORDER | SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(hwnd, GWL_STYLE, savedStyle);
            SetWindowPlacement(hwnd, &savedPlacement);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        }
        emit_window_state(this);
    }

    void set_always_on_top(bool on) override { SetWindowPos(hwnd, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
    void set_drag_regions(std::vector<WebRect>, bool) override {}
    void reload() override {
        if (view) view->Navigate(page_url(main ? "index.html" : url).c_str());
    }

    void capture(std::function<void(std::string)> done) override {
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(nullptr, 0));
        if (!view || !stream) return done({});
        auto finish = std::make_shared<std::function<void(std::string)>>(std::move(done));
        const HRESULT hr = view->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream.Get(),
            Callback<ICoreWebView2CapturePreviewCompletedHandler>([stream, finish](HRESULT result) -> HRESULT {
                std::string png;
                STATSTG st{};
                if (SUCCEEDED(result) && SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME))) {
                    png.resize((size_t)st.cbSize.QuadPart);
                    LARGE_INTEGER zero{};
                    ULONG got = 0;
                    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
                    stream->Read(png.data(), (ULONG)png.size(), &got);
                    png.resize(got);
                }
                (*finish)(std::move(png));
                return S_OK;
            }).Get());
        if (FAILED(hr)) (*finish)({});
    }
    double zoom() override { return zoomFactor; }
    double set_zoom(double z) override {
        zoomFactor = z;
        if (controller) controller->put_ZoomFactor(z);
        return zoomFactor;
    }
    double scale() override { return dpi_scale(hwnd); }
    bool supports_css_drag() override { return true; }
    void set_background(const std::string& color) override {
        unsigned rgb = 0;
        if (color.size() != 7 || color[0] != '#' || std::sscanf(color.c_str() + 1, "%06x", &rgb) != 1) return;
        background = RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
        ComPtr<ICoreWebView2Controller2> c2;
        if (controller && SUCCEEDED(controller.As(&c2))) c2->put_DefaultBackgroundColor(web_background());
        InvalidateRect(hwnd, nullptr, TRUE);
    }

    COREWEBVIEW2_COLOR web_background() const {
        return { (BYTE)(backdrop ? 0 : 255), GetRValue(background), GetGValue(background), GetBValue(background) };
    }

    bool set_backdrop(const std::string& kind, bool dark) override {
        const int type = kind == "mica" ? 2 : kind == "acrylic" ? 3 : kind == "mica-alt" ? 4 : 1;
        BOOL d = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20, &d, sizeof d);
        const bool ok = SUCCEEDED(DwmSetWindowAttribute(hwnd, 38, &type, sizeof type));
        backdrop = ok && type != 1;
        MARGINS m = backdrop ? MARGINS{ -1, -1, -1, -1 } : MARGINS{ 0, 0, 0, 0 };
        DwmExtendFrameIntoClientArea(hwnd, &m);
        ComPtr<ICoreWebView2Controller2> c2;
        if (controller && SUCCEEDED(controller.As(&c2))) c2->put_DefaultBackgroundColor(web_background());
        InvalidateRect(hwnd, nullptr, TRUE);
        if (type != 1 && !ok) jsp::log::info("web", "[" + id + "] the " + kind + " backdrop needs Windows 11");
        return backdrop == (type != 1);
    }

    Json drop() override {
        Json paths = Json::array(), resolved = Json::array();
        for (const auto& p : dropPaths) {
            paths.push(p);
            resolved.push(Json());
        }
        return Json::object().set("sessionId", dropSession).set("paths", paths).set("resolvedPaths", resolved).set("source", "external");
    }

    void teardown() {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (controller) controller->Close();
        controller.Reset();
        view.Reset();
    }
};

class WinWebPanel final : public WinWebWindow {
public:
    using WinWebWindow::WinWebWindow;
    WindowState state() override {
        WindowState s;
        RECT r;
        GetWindowRect(hwnd, &r);
        const HWND focus = GetFocus();
        s.focused = focus && (focus == hwnd || IsChild(hwnd, focus));
        s.bounds = { (double)r.left, (double)r.top, (double)(r.right - r.left), (double)(r.bottom - r.top) };
        return s;
    }
    void set_bounds(const WebRect&) override {}
    WebRect set_min_size(double, double) override { return {}; }
    void set_frameless(bool) override {}
    void minimize() override {}
    void maximize() override {}
    void restore() override {}
    void close() override {}
    void focus() override { SetFocus(hwnd); }
    void set_title(const std::string&) override {}
    std::string title() override { return "Web Panel"; }
    void start_drag() override {}
    void titlebar_double_click() override {}
    void set_fullscreen(bool) override {}
    void set_always_on_top(bool) override {}
    bool supports_css_drag() override { return false; }
    bool set_backdrop(const std::string&, bool) override { return false; }
};

WinWebWindow* from(HWND h) { return reinterpret_cast<WinWebWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA)); }

void forget(WinWebWindow* w) {
    detach(w);
    w->teardown();
    auto& l = live();
    for (auto it = l.begin(); it != l.end(); ++it)
        if (it->get() == w) {
            WinWebWindow* raw = it->release();
            l.erase(it);
            fb2k::inMainThread([raw] { delete raw; });
            break;
        }
    if (live().empty()) stop();
}

int frame_x(HWND h) {
    const UINT dpi = GetDpiForWindow(h);
    return GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}
int frame_y(HWND h) {
    const UINT dpi = GetDpiForWindow(h);
    return GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

constexpr UINT kTrayMessage = WM_APP + 0x42;
constexpr UINT_PTR kCursorTimer = 0x43;
constexpr UINT kThumbButtons = 7;
UINT g_taskbarCreated = 0, g_buttonCreated = 0;
HWND g_trayOwner = nullptr;
HICON g_trayIcon = nullptr;
std::string g_trayIconKey;
ComPtr<ITaskbarList3> g_taskbar;
bool g_thumbAdded = false;
std::vector<TaskbarButton> g_thumbWanted;
std::string g_thumbIds[kThumbButtons];
HICON g_thumbIcons[kThumbButtons] = {};

HWND main_hwnd() {
    auto* m = static_cast<WinWebWindow*>(find_window("main"));
    return m ? m->hwnd : nullptr;
}

HICON icon_from(const std::string& ico, int size) {
    std::size_t off = 0, len = 0;
    if (!ico_pick(ico, size, off, len)) return nullptr;
    return CreateIconFromResourceEx(reinterpret_cast<PBYTE>(const_cast<char*>(ico.data() + off)), (DWORD)len, TRUE, 0x00030000, size, size, LR_DEFAULTCOLOR);
}

ITaskbarList3* taskbar() {
    if (!g_taskbar && SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_taskbar))) && FAILED(g_taskbar->HrInit())) g_taskbar.Reset();
    return g_taskbar.Get();
}

bool apply_thumb_buttons() {
    HWND h = main_hwnd();
    ITaskbarList3* tb = h ? taskbar() : nullptr;
    if (!tb || (g_thumbWanted.empty() && !g_thumbAdded)) return false;
    const int size = GetSystemMetrics(SM_CXSMICON);
    THUMBBUTTON b[kThumbButtons] = {};
    HICON icons[kThumbButtons] = {};
    for (UINT i = 0; i < kThumbButtons; i++) {
        b[i].iId = i;
        b[i].dwMask = THB_FLAGS;
        b[i].dwFlags = THBF_HIDDEN;
        g_thumbIds[i].clear();
        if (i >= g_thumbWanted.size()) continue;
        const TaskbarButton& w = g_thumbWanted[i];
        g_thumbIds[i] = w.id;
        icons[i] = icon_from(w.icon, size);
        b[i].dwMask = THB_FLAGS | THB_TOOLTIP | (icons[i] ? THB_ICON : (THUMBBUTTONMASK)0);
        b[i].hIcon = icons[i];
        wcsncpy_s(b[i].szTip, widen(w.tooltip).c_str(), _TRUNCATE);
        b[i].dwFlags = (w.enabled ? THBF_ENABLED : THBF_DISABLED) | (w.visible ? (THUMBBUTTONFLAGS)0 : THBF_HIDDEN);
    }
    const HRESULT hr = g_thumbAdded ? tb->ThumbBarUpdateButtons(h, kThumbButtons, b) : tb->ThumbBarAddButtons(h, kThumbButtons, b);
    if (SUCCEEDED(hr)) g_thumbAdded = true;
    for (UINT i = 0; i < kThumbButtons; i++) {
        if (g_thumbIcons[i]) DestroyIcon(g_thumbIcons[i]);
        g_thumbIcons[i] = icons[i];
    }
    return SUCCEEDED(hr);
}

void tray_menu(HWND h) {
    const std::vector<TrayItem> items = tray_state().items;
    if (items.empty()) return;
    HMENU m = CreatePopupMenu();
    for (std::size_t i = 0; i < items.size(); i++) {
        const TrayItem& it = items[i];
        if (it.separator) AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        else AppendMenuW(m, MF_STRING | (it.title || !it.enabled ? MF_GRAYED : 0) | (it.checked ? MF_CHECKED : 0), i + 1, widen(it.label).c_str());
    }
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(h);
    const int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, p.x, p.y, 0, h, nullptr);
    PostMessageW(h, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd > 0 && (std::size_t)cmd <= items.size()) tray_chosen(items[(std::size_t)cmd - 1].id);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WinWebWindow* w = from(hwnd);
    if (w && w->main && g_hook) {
        LRESULT ret = 0;
        if (g_hook(hwnd, msg, wp, lp, &ret)) return ret;
    }
    if (w && w->main) {
        if (msg == kTrayMessage) {
            switch (LOWORD(lp)) {
            case WM_LBUTTONUP: tray_clicked(false); break;
            case WM_LBUTTONDBLCLK: tray_clicked(true); break;
            case WM_RBUTTONUP:
            case WM_CONTEXTMENU: tray_menu(hwnd); break;
            }
            return 0;
        }
        if (g_taskbarCreated && msg == g_taskbarCreated) {
            g_trayOwner = nullptr;
            g_thumbAdded = false;
            tray_update();
            apply_thumb_buttons();
            return 0;
        }
        if (g_buttonCreated && msg == g_buttonCreated) {
            g_thumbAdded = false;
            apply_thumb_buttons();
        }
    }
    switch (msg) {
    case WM_COMMAND:
        if (w && w->main && HIWORD(wp) == THBN_CLICKED && LOWORD(wp) < kThumbButtons && !g_thumbIds[LOWORD(wp)].empty()) {
            taskbar_clicked(g_thumbIds[LOWORD(wp)]);
            return 0;
        }
        break;
    case WM_SYSCOMMAND:
        if (w && w->main && (wp & 0xFFF0) == SC_MINIMIZE && tray_state().hideOnMinimize) {
            hide_main_window();
            return 0;
        }
        break;
    case WM_NCCALCSIZE:
        if (w && wp && w->frameless && !w->pageFullscreen) {
            auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
            if (IsZoomed(hwnd)) {
                p->rgrc[0].left += frame_x(hwnd);
                p->rgrc[0].right -= frame_x(hwnd);
                p->rgrc[0].top += frame_y(hwnd);
                p->rgrc[0].bottom -= frame_y(hwnd);
                return 0;
            }
            const LONG top = p->rgrc[0].top;
            DefWindowProcW(hwnd, msg, wp, lp);
            p->rgrc[0].top = top;
            return 0;
        }
        break;
    case WM_NCHITTEST:
        if (w && w->frameless && !w->pageFullscreen && !IsZoomed(hwnd)) {
            const LRESULT hit = DefWindowProcW(hwnd, msg, wp, lp);
            if (hit != HTCLIENT) return hit;
            POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            RECT r;
            GetWindowRect(hwnd, &r);
            return p.y < r.top + frame_y(hwnd) ? HTTOP : HTCLIENT;
        }
        break;
    case WM_NCMOUSEMOVE:
        if (on_wine()) SetTimer(hwnd, kCursorTimer, 50, nullptr);
        break;
    case WM_TIMER:
        if (wp == kCursorTimer) {
            POINT p;
            if (GetCursorPos(&p) && SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == HTCLIENT) {
                KillTimer(hwnd, kCursorTimer);
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            }
            return 0;
        }
        break;
    case WM_SIZE:
        if (w) {
            w->fit();
            if (find_window(w->id)) emit_window_state(w);
        }
        break;
    case WM_MOVE:
        if (w) {
            if (w->controller) w->controller->NotifyParentWindowPositionChanged();
            if (find_window(w->id)) emit_window_state(w);
        }
        break;
    case WM_ACTIVATE:
        if (w && find_window(w->id)) {
            emit_to(w->id, "window:activated", Json::object().set("active", LOWORD(wp) != WA_INACTIVE));
            emit_window_state(w);
        }
        break;
    case WM_SETFOCUS:
        if (w && w->controller) w->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case WM_GETMINMAXINFO:
        if (w && (w->minW || w->minH)) {
            RECT r, c;
            GetWindowRect(hwnd, &r);
            GetClientRect(hwnd, &c);
            auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
            mm->ptMinTrackSize.x = std::max<LONG>(mm->ptMinTrackSize.x, w->minW + (r.right - r.left) - c.right);
            mm->ptMinTrackSize.y = std::max<LONG>(mm->ptMinTrackSize.y, w->minH + (r.bottom - r.top) - c.bottom);
            return 0;
        }
        break;
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(hwnd, &r);
        HBRUSH b = CreateSolidBrush(w && w->backdrop ? RGB(0, 0, 0) : w ? w->background : RGB(18, 18, 18));
        FillRect(reinterpret_cast<HDC>(wp), &r, b);
        DeleteObject(b);
        return 1;
    }
    case WM_PAINT:
        if (g_envFailed) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT r;
            GetClientRect(hwnd, &r);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(230, 230, 230));
            const wchar_t* missing = L"The Web UI needs the Microsoft Edge WebView2 Runtime.\nInstall it from https://go.microsoft.com/fwlink/p/?LinkId=2124703 and restart foobar2000.";
            HFONT font = CreateFontW(-(int)(20 * dpi_scale(hwnd)), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HGDIOBJ old = SelectObject(dc, font);
            RECT size = r;
            DrawTextW(dc, missing, -1, &size, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
            r.top = std::max(r.top, (r.bottom - (size.bottom - size.top)) / 2);
            DrawTextW(dc, missing, -1, &r, DT_CENTER | DT_WORDBREAK);
            SelectObject(dc, old);
            DeleteObject(font);
            EndPaint(hwnd, &ps);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (w && w->main) {
            if (tray_state().hideOnClose) hide_main_window();
            else standard_commands::main_exit();
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (w && w->main) {
            g_thumbAdded = false;
            WINDOWPLACEMENT wpl{ sizeof wpl };
            if (GetWindowPlacement(hwnd, &wpl)) g_placement = wpl;
        }
        break;
    case WM_NCDESTROY:
        if (w) {
            const bool popup = !w->main && !w->panel;
            const std::string wid = w->id;
            forget(w);
            if (popup) emit("window:popupClosed", Json::object().set("windowId", wid));
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

WinWebWindow* add(std::unique_ptr<WinWebWindow> w) {
    WinWebWindow* raw = w.get();
    live().push_back(std::move(w));
    attach(raw);
    raw->start();
    return raw;
}

HWND make_hwnd(const std::wstring& title, DWORD style, DWORD exStyle, int x, int y, int w, int h, HWND owner) {
    register_class();
    HWND hwnd = CreateWindowExW(exStyle, kClass, title.c_str(), style, x, y, w, h, owner, nullptr, core_api::get_my_instance(), nullptr);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);
    if (fb2k::hicon_t big = ui_control::get()->load_main_icon(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)))
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    if (fb2k::hicon_t little = ui_control::get()->load_main_icon(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)))
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(little));
    return hwnd;
}

HWND create_main_window() {
    if (!g_taskbarCreated) g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (!g_buttonCreated) g_buttonCreated = RegisterWindowMessageW(L"TaskbarButtonCreated");
    start();
    const double k = GetDpiForSystem() / 96.0;
    HWND hwnd = make_hwnd(L"foobar2000", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, CW_USEDEFAULT, CW_USEDEFAULT, (int)(1280 * k), (int)(800 * k), nullptr);
    const bool migrating = !origin_migrated();
    WinWebWindow* w = add(std::make_unique<WinWebWindow>("main", hwnd, migrating ? widen(kMigrateUrl) : page_url("index.html")));
    w->main = true;
    if (migrating)
        g_migrateWait = fb2k::registerTimer(10, [] {
            fb2k::inMainThread([] { g_migrateWait.release(); });
            for (auto& x : live()) {
                LPWSTR src = nullptr;
                if (!x->main || !x->view || FAILED(x->view->get_Source(&src)) || take(src) != kMigrateUrl) continue;
                jsp::log::warn("web", "the saved page values could not be read; trying again next start");
                x->view->Navigate(page_url("index.html").c_str());
            }
        });
    WINDOWPLACEMENT p = g_placement;
    if (p.length == sizeof(WINDOWPLACEMENT)) {
        const int show = p.showCmd == SW_SHOWMINIMIZED ? SW_SHOWNORMAL : (int)p.showCmd;
        p.showCmd = SW_HIDE;
        SetWindowPlacement(hwnd, &p);
        ShowWindow(hwnd, show);
    } else {
        ShowWindow(hwnd, SW_SHOWNORMAL);
    }
    return hwnd;
}

void shutdown_all() {
    while (!live().empty()) {
        WinWebWindow* w = live().back().get();
        HWND h = w->hwnd;
        forget(w);
        DestroyWindow(h);
    }
    g_migrateWait.release();
    g_hook = nullptr;
    stop();
}

std::wstring quote_arg(const std::string& a) {
    std::wstring s = widen(a);
    if (!s.empty() && s.find_first_of(L" \t\"") == std::wstring::npos) return s;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

}

namespace jsp::web {

std::string platform_name() { return "windows"; }

void tray_update() {
    const TrayState& t = tray_state();
    HWND h = t.shown ? main_hwnd() : g_trayOwner;
    if (!h) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof nid;
    nid.hWnd = h;
    nid.uID = 1;
    if (!t.shown) {
        if (g_trayOwner) Shell_NotifyIconW(NIM_DELETE, &nid);
        g_trayOwner = nullptr;
        if (g_trayIcon) DestroyIcon(g_trayIcon);
        g_trayIcon = nullptr;
        g_trayIconKey.clear();
        return;
    }
    const std::string key = t.player ? std::string("player") : "ico:" + t.icon;
    if (!g_trayIcon || key != g_trayIconKey) {
        const int size = GetSystemMetrics(SM_CXSMICON);
        HICON icon = t.player ? (HICON)ui_control::get()->load_main_icon(size, size) : icon_from(t.icon, size);
        if (!icon) icon = (HICON)ui_control::get()->load_main_icon(size, size);
        if (g_trayIcon) DestroyIcon(g_trayIcon);
        g_trayIcon = icon;
        g_trayIconKey = key;
    }
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayMessage;
    nid.hIcon = g_trayIcon;
    wcsncpy_s(nid.szTip, widen(t.tooltip.empty() ? std::string("foobar2000") : t.tooltip).c_str(), _TRUNCATE);
    if (g_trayOwner == h) {
        Shell_NotifyIconW(NIM_MODIFY, &nid);
        return;
    }
    if (Shell_NotifyIconW(NIM_ADD, &nid)) g_trayOwner = h;
    else jsp::log::warn("web", "the notification area icon could not be added");
}

void show_main_window() {
    HWND h = main_hwnd();
    if (!h) return;
    if (!IsWindowVisible(h)) ShowWindow(h, SW_SHOW);
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    SetForegroundWindow(h);
}

void hide_main_window() {
    if (HWND h = main_hwnd()) ShowWindow(h, SW_HIDE);
}

bool taskbar_buttons(const std::vector<TaskbarButton>& buttons) {
    g_thumbWanted = buttons;
    apply_thumb_buttons();
    return true;
}

bool taskbar_progress(const std::string& state, double value) {
    HWND h = main_hwnd();
    ITaskbarList3* tb = h ? taskbar() : nullptr;
    if (!tb) return true;
    const TBPFLAG flag = state == "normal" ? TBPF_NORMAL : state == "paused" ? TBPF_PAUSED : state == "error" ? TBPF_ERROR : state == "indeterminate" ? TBPF_INDETERMINATE : TBPF_NOPROGRESS;
    tb->SetProgressState(h, flag);
    if (flag == TBPF_NORMAL || flag == TBPF_PAUSED || flag == TBPF_ERROR) tb->SetProgressValue(h, (ULONGLONG)(value * 1000), 1000);
    return true;
}

PowerState power_state() {
    PowerState p;
    SYSTEM_POWER_STATUS st{};
    if (!GetSystemPowerStatus(&st)) return p;
    p.onBattery = st.ACLineStatus == 0;
    p.saver = st.SystemStatusFlag == 1;
    if (st.BatteryLifePercent <= 100 && !(st.BatteryFlag & 128)) p.percent = st.BatteryLifePercent;
    return p;
}

std::string bridge_transport() {
    return "  const W = window.chrome.webview;\n"
           "  const pending = new Map();\n"
           "  let seq = 0, drops = 0;\n"
           "  W.addEventListener('message', (e) => { const d = e.data; if (!d || typeof d !== 'object' || !('__jspReply' in d)) return; const f = pending.get(d.__jspReply); if (f) { pending.delete(d.__jspReply); f(d.result); } });\n"
           "  addEventListener('drop', (e) => { const f = e.dataTransfer && e.dataTransfer.files; if (f && f.length && W.postMessageWithAdditionalObjects) W.postMessageWithAdditionalObjects({ drop: 'drag-' + (++drops) }, f); }, true);\n"
           "  const T = {\n"
           "    call: (m, p) => new Promise((resolve) => { const id = ++seq; pending.set(id, resolve); W.postMessage({ id, method: m, params: p }); }),\n"
           "    sub: (e, on) => W.postMessage({ sub: e, on }),\n"
           "    log: (level, text) => W.postMessage({ log: level, text }),\n"
           "  };\n";
}

WebWindow* open_popup(const Call& c, const std::string& wid) {
    WinWebWindow* main = static_cast<WinWebWindow*>(find_window("main"));
    const std::string url = c.str("url");
    const bool frame = c.flag("frame", true), resizable = c.flag("resizable", true);
    const double k = main ? dpi_scale(main->hwnd) : GetDpiForSystem() / 96.0;
    const int width = c.number("width") > 0 ? (int)c.number("width") : (int)(800 * k), height = c.number("height") > 0 ? (int)c.number("height") : (int)(600 * k);
    DWORD style = frame ? (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX) : WS_POPUP;
    if (resizable) style |= WS_THICKFRAME | (frame ? WS_MAXIMIZEBOX : 0);
    RECT r{ 0, 0, width, height };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, (UINT)(k * 96));
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (c.has("x") && c.has("y")) {
        x = (int)c.number("x");
        y = (int)c.number("y");
    } else if (main) {
        RECT m;
        GetWindowRect(main->hwnd, &m);
        x = m.left + ((m.right - m.left) - (r.right - r.left)) / 2;
        y = m.top + ((m.bottom - m.top) - (r.bottom - r.top)) / 2;
    }
    HWND hwnd = make_hwnd(widen(c.str("title", "foobar2000")), style | WS_CLIPCHILDREN, c.flag("alwaysOnTop") ? WS_EX_TOPMOST : 0, x, y, r.right - r.left, r.bottom - r.top,
                          nullptr);
    if (!hwnd) return nullptr;
    std::wstring target;
    if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("data:", 0) == 0) target = widen(url);
    else {
        const std::string page = url.empty() ? "index.html" : url;
        target = page_url(page + (page.find('?') == std::string::npos ? "?" : "&") + "windowId=" + wid);
    }
    WinWebWindow* w = add(std::make_unique<WinWebWindow>(wid, hwnd, target));
    w->url = url;
    w->profile = c.str("profile", "legacy");
    if (c.number("minWidth") > 0 || c.number("minHeight") > 0) {
        w->minW = (int)c.number("minWidth");
        w->minH = (int)c.number("minHeight");
    }
    ShowWindow(hwnd, SW_SHOWNORMAL);
    return w;
}

void file_dialog(WebWindow* parent, const FileDialog& spec, std::function<void(std::vector<std::string>)> done) {
    std::vector<std::string> out;
    ComPtr<IFileDialog> d;
    const bool save = spec.kind == FileDialog::Kind::Save;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return done(out);
    FILEOPENDIALOGOPTIONS opts = 0;
    d->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
    if (spec.kind == FileDialog::Kind::Folder) opts |= FOS_PICKFOLDERS;
    if (spec.multiple && !save) opts |= FOS_ALLOWMULTISELECT;
    d->SetOptions(opts);
    if (!spec.title.empty()) d->SetTitle(widen(spec.title).c_str());
    if (!spec.defaultName.empty()) d->SetFileName(widen(spec.defaultName).c_str());
    if (!spec.defaultPath.empty()) {
        std::wstring p = widen(spec.defaultPath);
        if (!PathIsDirectoryW(p.c_str())) PathRemoveFileSpecW(p.data()), p.resize(wcslen(p.c_str()));
        ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(p.c_str(), nullptr, IID_PPV_ARGS(&folder)))) d->SetFolder(folder.Get());
    }
    std::wstring pattern;
    bool any = false;
    for (const auto& ext : spec.extensions) {
        if (ext == "*") any = true;
        else pattern += (pattern.empty() ? L"*." : L";*.") + widen(ext);
    }
    if (!pattern.empty() && !any && spec.kind != FileDialog::Kind::Folder) {
        COMDLG_FILTERSPEC f{ pattern.c_str(), pattern.c_str() };
        d->SetFileTypes(1, &f);
    }
    HWND owner = parent ? static_cast<WinWebWindow*>(parent)->hwnd : core_api::get_main_window();
    if (SUCCEEDED(d->Show(owner))) {
        auto add_item = [&out](IShellItem* item) {
            LPWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out.push_back(take(path));
        };
        ComPtr<IFileOpenDialog> open;
        ComPtr<IShellItemArray> items;
        if (!save && SUCCEEDED(d.As(&open)) && SUCCEEDED(open->GetResults(&items))) {
            DWORD n = 0;
            items->GetCount(&n);
            for (DWORD i = 0; i < n; ++i) {
                ComPtr<IShellItem> item;
                if (SUCCEEDED(items->GetItemAt(i, &item))) add_item(item.Get());
            }
        } else {
            ComPtr<IShellItem> item;
            if (SUCCEEDED(d->GetResult(&item))) add_item(item.Get());
        }
    }
    done(out);
}

bool reveal_path(const std::string& path) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(widen(path).c_str(), nullptr, &pidl, 0, nullptr))) return false;
    const HRESULT hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
    CoTaskMemFree(pidl);
    return SUCCEEDED(hr);
}

bool open_url(const std::string& url) { return (INT_PTR)ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL) > 32; }

Json spawn_process(const std::string& executable, const std::vector<std::string>& args, const std::string& cwd, long long waitMs) {
    std::string exe = executable;
    exe.erase(0, exe.find_first_not_of(" \t\"'"));
    exe.erase(exe.find_last_not_of(" \t\"'") + 1);
    wchar_t found[MAX_PATH] = {};
    const std::wstring wexe = widen(exe);
    if (!SearchPathW(nullptr, wexe.c_str(), L".exe", MAX_PATH, found, nullptr)) fail("NOT_FOUND", exe + " was not found");
    std::wstring cmd = quote_arg(narrow(found));
    for (const auto& a : args) cmd += L" " + quote_arg(a);
    STARTUPINFOW si{ sizeof si };
    PROCESS_INFORMATION pi{};
    const std::wstring wcwd = widen(cwd);
    if (!CreateProcessW(found, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, cwd.empty() ? nullptr : wcwd.c_str(), &si, &pi))
        fail("OPERATION_FAILED", "CreateProcess failed (" + std::to_string(GetLastError()) + ")");
    CloseHandle(pi.hThread);
    Json r = Json::object().set("processId", (long long)pi.dwProcessId);
    if (waitMs > 0 && WaitForSingleObject(pi.hProcess, (DWORD)waitMs) == WAIT_OBJECT_0) {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        if (code != 0) fail("OPERATION_FAILED", "exited with " + std::to_string(code));
        return r.set("exited", true).set("exitCode", (long long)code);
    }
    CloseHandle(pi.hProcess);
    return r;
}

int popup_menu(WebWindow* window, const jsp::Menu& menu) {
    WinWebWindow* w = static_cast<WinWebWindow*>(window);
    if (!w) {
        if (live().empty()) return 0;
        w = live().front().get();
    }
    POINT p;
    GetCursorPos(&p);
    ScreenToClient(w->hwnd, &p);
    return jsp::make_owner_surface(w->hwnd)->popup_menu(p.x, p.y, menu);
}

}

namespace {

class web_user_interface : public user_interface {
public:
    const char* get_name() override { return "Web UI (JS Panel)"; }
    fb2k::hwnd_t init(HookProc_t hook) override {
        g_hook = hook;
        m_window = create_main_window();
        return m_window;
    }
    void shutdown() override {
        shutdown_all();
        m_window = nullptr;
    }
    void activate() override {
        if (m_window) show_main_window();
    }
    void hide() override {
        if (m_window) ShowWindow(m_window, SW_MINIMIZE);
    }
    bool is_visible() override { return m_window && IsWindowVisible(m_window) && !IsIconic(m_window); }
    GUID get_guid() override { return kWebUiGuid; }
    void override_statusbar_text(const char*) override {}
    void revert_statusbar_text() override {}
    void show_now_playing() override { activate(); }

private:
    HWND m_window = nullptr;
};
service_factory_single_t<web_user_interface> g_webUi;

int g_panelSeq = 0;

class WebPanelInstance : public ui_element_instance {
public:
    WebPanelInstance(HWND parent) {
        start();
        m_hwnd = make_hwnd(L"Web Panel", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, 0, parent);
        add(std::make_unique<WinWebPanel>("panel-" + std::to_string(++g_panelSeq), m_hwnd, page_url("index.html")))->panel = true;
    }
    ~WebPanelInstance() {
        if (IsWindow(m_hwnd)) DestroyWindow(m_hwnd);
    }
    fb2k::hwnd_t get_wnd() override { return m_hwnd; }
    void set_configuration(ui_element_config::ptr) override {}
    ui_element_config::ptr get_configuration() override { return ui_element_config::g_create_empty(kWebPanelGuid); }
    GUID get_guid() override { return kWebPanelGuid; }
    GUID get_subclass() override { return ui_element_subclass_utility; }

private:
    HWND m_hwnd = nullptr;
};

class web_panel_element : public ui_element {
public:
    GUID get_guid() override { return kWebPanelGuid; }
    GUID get_subclass() override { return ui_element_subclass_utility; }
    void get_name(pfc::string_base& out) override { out = kWebPanelName; }
    bool get_description(pfc::string_base& out) override {
        out = "JS Panel: the Web UI template (an HTML page) as a panel in the layout.";
        return true;
    }
    ui_element_instance_ptr instantiate(fb2k::hwnd_t parent, ui_element_config::ptr, ui_element_instance_callback_ptr) override {
        return fb2k::service_new<WebPanelInstance>(parent);
    }
    ui_element_config::ptr get_default_configuration() override { return ui_element_config::g_create_empty(kWebPanelGuid); }
    ui_element_children_enumerator_ptr enumerate_children(ui_element_config::ptr) override { return nullptr; }
};
FB2K_SERVICE_FACTORY(web_panel_element);

class web_initquit : public initquit {
public:
    void on_quit() override { shutdown_all(); }
};
FB2K_SERVICE_FACTORY(web_initquit);

}
