#include "win_sdk.h"
#include "platform/win/dark_mode.h"
#include "platform/win/gdi_canvas.h"
#include "../../core/prefs_store.h"
#include "../../core/diagnostics.h"
#include "../../core/platform.h"
#include "../../web/host.h"
#include "update/updater.h"
#include <commctrl.h>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace jsp {

namespace {

namespace dark = pui::win::dark;
namespace text = prefs_text;

std::wstring widen(const std::string& s) { return std::wstring(pfc::stringcvt::string_wide_from_utf8(s.c_str())); }
std::string narrow(const std::wstring& s) { return std::string(pfc::stringcvt::string_utf8_from_wide(s.c_str())); }

std::wstring get_text(HWND ctl) {
    const int n = GetWindowTextLengthW(ctl);
    std::wstring w((size_t)std::max(n, 0), L'\0');
    if (n > 0) GetWindowTextW(ctl, &w[0], n + 1);
    return w;
}

void set_text(HWND ctl, const std::string& s) { SetWindowTextW(ctl, widen(s).c_str()); }

std::wstring crlf(const std::string& s) {
    std::string out;
    out.reserve(s.size() + s.size() / 16);
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r')) out += '\r';
        out += s[i];
    }
    return widen(out);
}

void fill_combo(HWND combo, const std::vector<std::string>& labels, int sel) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto& l : labels) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)widen(l).c_str());
    SendMessageW(combo, CB_SETCURSEL, sel, 0);
}

bool checked(HWND b) { return SendMessageW(b, BM_GETCHECK, 0, 0) == BST_CHECKED; }
void check(HWND b, bool on) { SendMessageW(b, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }

enum {
    kIdTab = 1001,
    kIdHotReload = 1010, kIdScaleDpi, kIdNavidrome, kIdFontFace, kIdFontSize,
    kIdTemplate = 1020, kIdBrowse, kIdInstall, kIdOpenFolder, kIdPreview,
    kIdFile = 1030, kIdCode, kIdSave, kIdRevert,
    kIdMcpEnabled = 1035, kIdMcpEye, kIdMcpNewToken, kIdMcpClient, kIdMcpCopy,
    kIdVerbose = 1040, kIdCopyDiag, kIdOpenLog, kIdReport, kIdCheckUpdates,
};

const wchar_t* kRootClass = L"foo_js_panel_prefs";
const wchar_t* kPageClass = L"foo_js_panel_prefs_page";
constexpr int kPages = 5;

class PrefsInstance : public preferences_page_instance, private ui_config_callback_impl {
public:
    PrefsInstance(HWND parent, preferences_page_callback::ptr callback) : m_callback(callback) {
        register_classes();
        m_model.load();
        m_wnd = CreateWindowExW(WS_EX_CONTROLPARENT, kRootClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, parent, nullptr,
                                core_api::get_my_instance(), this);
    }

    t_uint32 get_state() override {
        t_uint32 s = preferences_state::resettable | preferences_state::dark_mode_supported;
        if (m_model.changed()) s |= preferences_state::changed;
        return s;
    }
    fb2k::hwnd_t get_wnd() override { return m_wnd; }

    void apply() override {
        m_model.apply();
        refresh();
        m_callback->on_state_changed();
    }

    void reset() override {
        m_model.reset();
        refresh();
        m_callback->on_state_changed();
    }

private:
    void ui_colors_changed() override {
        if (m_wnd && IsWindow(m_wnd)) apply_theme();
    }

    void apply_theme() {
        m_dark = dark::enabled();
        dark::theme_children(m_wnd, m_dark);
        for (HWND page : m_pages) dark::theme_children(page, m_dark);
        RedrawWindow(m_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
    }

    static void register_classes() {
        static bool done = false;
        if (done) return;
        done = true;
        INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TAB_CLASSES };
        InitCommonControlsEx(&icc);
        for (const wchar_t* cls : { kRootClass, kPageClass }) {
            WNDCLASSEXW wc = { sizeof(wc) };
            wc.lpfnWndProc = WndProc;
            wc.hInstance = core_api::get_my_instance();
            wc.lpszClassName = cls;
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
            RegisterClassExW(&wc);
        }
    }

    HWND child(HWND parent, const wchar_t* cls, const std::string& label, DWORD style, int id = 0, DWORD ex = 0) {
        HWND h = CreateWindowExW(ex, cls, widen(label).c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, parent, (HMENU)(INT_PTR)id,
                                 core_api::get_my_instance(), nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)m_font, TRUE);
        return h;
    }
    HWND label(HWND parent, const char* s) { return child(parent, L"STATIC", s, SS_NOPREFIX); }
    HWND button(HWND parent, const char* s, int id) { return child(parent, L"BUTTON", s, WS_TABSTOP, id); }
    HWND checkbox(HWND parent, const char* s, int id) { return child(parent, L"BUTTON", s, WS_TABSTOP | BS_AUTOCHECKBOX, id); }

    void create_controls(HWND wnd) {
        m_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, pui::gfx::installed_face("").c_str());
        m_monoFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
        m_tab = child(wnd, WC_TABCONTROLW, "", WS_TABSTOP | WS_CLIPSIBLINGS, kIdTab);
        dark::subclass_tab(m_tab, &m_dark);
        m_credit[0] = child(wnd, L"STATIC", text::kAuthor, SS_NOPREFIX);
        m_credit[1] = child(wnd, L"STATIC", text::version_line(component_version()), SS_NOPREFIX);
        m_credit[2] = child(wnd, L"STATIC", text::kSourceUrl, SS_NOPREFIX);
        for (const char* t : text::kTabs) {
            const std::wstring name = widen(t);
            TCITEMW ti = {};
            ti.mask = TCIF_TEXT;
            ti.pszText = (LPWSTR)name.c_str();
            TabCtrl_InsertItem(m_tab, TabCtrl_GetItemCount(m_tab), &ti);
        }
        for (HWND& p : m_pages)
            p = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0, wnd, nullptr, core_api::get_my_instance(), this);
        SetWindowPos(m_tab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        HWND p = m_pages[0];
        m_hotReload = checkbox(p, text::kHotReload, kIdHotReload);
        m_hotReloadNote = label(p, text::kHotReloadNote);
        m_scaleDpi = checkbox(p, text::kScaleDpi, kIdScaleDpi);
        m_scaleDpiNote = label(p, text::kScaleDpiNote);
        m_navidrome = checkbox(p, text::kNavidrome, kIdNavidrome);
        m_navidromeNote = label(p, text::kNavidromeNote);
        m_fontLabel = label(p, text::kFont);
        m_fontFace = child(p, L"EDIT", "", WS_TABSTOP | ES_AUTOHSCROLL, kIdFontFace, WS_EX_CLIENTEDGE);
        m_fontSizeLabel = label(p, text::kFontSize);
        m_fontSize = child(p, L"EDIT", "", WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, kIdFontSize, WS_EX_CLIENTEDGE);
        m_fontNote = label(p, text::kFontNote);

        p = m_pages[1];
        m_templateLabel = label(p, text::kTemplate);
        m_template = child(p, L"COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, kIdTemplate);
        m_browse = button(p, text::kBrowse, kIdBrowse);
        m_install = button(p, text::kInstall, kIdInstall);
        m_openFolder = button(p, text::kOpenFolder, kIdOpenFolder);
        m_templateNote = label(p, text::kTemplateNote);
        m_preview = child(p, L"STATIC", "", SS_OWNERDRAW, kIdPreview);

        p = m_pages[2];
        m_fileLabel = label(p, text::kFile);
        m_file = child(p, L"COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, kIdFile);
        m_code = child(p, L"EDIT", "", WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN | ES_NOHIDESEL | WS_VSCROLL | WS_HSCROLL,
                       kIdCode, WS_EX_CLIENTEDGE);
        SendMessageW(m_code, EM_SETLIMITTEXT, 0, 0);
        SendMessageW(m_code, WM_SETFONT, (WPARAM)m_monoFont, TRUE);
        m_save = button(p, text::kSave, kIdSave);
        m_revert = button(p, text::kRevert, kIdRevert);
        m_codeStatus = child(p, L"STATIC", "", SS_NOPREFIX | SS_ENDELLIPSIS);
        m_codeNote = label(p, text::kCodeNote);

        p = m_pages[3];
        m_mcpEnabled = checkbox(p, text::kMcpEnabled, kIdMcpEnabled);
        m_mcpNote = label(p, text::kMcpNote);
        m_mcpStatusLabel = label(p, text::kMcpStatus);
        m_mcpStatus = child(p, L"STATIC", "", SS_NOPREFIX | SS_ENDELLIPSIS);
        m_mcpTokenLabel = label(p, text::kMcpToken);
        m_mcpToken = child(p, L"EDIT", "", ES_READONLY | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE);
        SendMessageW(m_mcpToken, WM_SETFONT, (WPARAM)m_monoFont, TRUE);
        m_mcpEye = button(p, "", kIdMcpEye);
        m_iconFont = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe MDL2 Assets");
        SendMessageW(m_mcpEye, WM_SETFONT, (WPARAM)m_iconFont, TRUE);
        m_mcpNewToken = button(p, text::kMcpNewToken, kIdMcpNewToken);
        m_mcpClientLabel = label(p, text::kMcpClient);
        m_mcpClient = child(p, L"COMBOBOX", "", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, kIdMcpClient);
        m_mcpCopy = button(p, text::kMcpCopy, kIdMcpCopy);
        m_mcpPreview = child(p, L"EDIT", "", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, 0, WS_EX_CLIENTEDGE);
        SendMessageW(m_mcpPreview, WM_SETFONT, (WPARAM)m_monoFont, TRUE);
        m_mcpMessage = label(p, "");
        m_tooltip = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP, 0, 0, 0, 0, wnd, nullptr, core_api::get_my_instance(), nullptr);

        p = m_pages[4];
        m_diagNote = label(p, text::kDiagNote);
        m_verbose = checkbox(p, text::kVerbose, kIdVerbose);
        m_verboseNote = label(p, text::kVerboseNote);
        m_copyDiag = button(p, text::kCopyDiagnostics, kIdCopyDiag);
        m_openLog = button(p, text::kOpenLogFolder, kIdOpenLog);
        m_report = button(p, text::kReportIssue, kIdReport);
        m_updates = button(p, text::kCheckUpdates, kIdCheckUpdates);
        m_diagStatus = label(p, "");
        m_logPath = child(p, L"STATIC", "", SS_NOPREFIX | SS_PATHELLIPSIS);

        ShowWindow(m_pages[0], SW_SHOW);
        apply_theme();
        refresh();
    }

    void refresh() {
        const bool was = m_updating;
        m_updating = true;
        const PrefsSettings& s = m_model.pending();
        check(m_hotReload, s.hotReload);
        check(m_scaleDpi, s.scaleDpi);
        check(m_navidrome, s.navidromeLibrary);
        set_text(m_fontFace, s.fontFace);
        set_text(m_fontSize, m_model.font_size_text());
        SendMessageW(m_fontFace, EM_SETCUEBANNER, TRUE, (LPARAM)widen(m_model.default_font_face()).c_str());
        SendMessageW(m_fontSize, EM_SETCUEBANNER, TRUE, (LPARAM)widen(m_model.default_font_size()).c_str());
        check(m_verbose, s.verbose);
        fill_combo(m_template, m_model.template_labels(), m_model.template_index());
        refresh_preview();
        const std::string log = m_model.log_path();
        set_text(m_logPath, std::string(text::kLogFile) + " " + (log.empty() ? text::kNoLog : log));
        refresh_code();
        refresh_mcp();
        m_updating = was;
    }

    void refresh_preview() {
        const std::string path = m_model.preview_image();
        m_previewImage = path.empty() ? nullptr : pui::gfx::decode_image_file(path);
        InvalidateRect(m_preview, nullptr, TRUE);
    }

    void draw_preview(const DRAWITEMSTRUCT* di) {
        namespace gfx = pui::gfx;
        const RECT& r = di->rcItem;
        const int w = r.right - r.left, h = r.bottom - r.top;
        if (w <= 0 || h <= 0) return;
        {
            gfx::GdiCanvas gdi(di->hDC, w, h);
            gfx::Canvas& cv = gdi;
            cv.fill_rect(gfx::Rect{ 0, 0, w, h }, gfx::Color(32, 32, 32));
            if (m_previewImage && m_previewImage->width() > 0 && m_previewImage->height() > 0) {
                const double s = std::min((double)w / m_previewImage->width(), (double)h / m_previewImage->height());
                const float dw = (float)(m_previewImage->width() * s), dh = (float)(m_previewImage->height() * s);
                cv.draw_image(*m_previewImage, gfx::RectF{ (w - dw) / 2, (h - dh) / 2, dw, dh }, gfx::RectF{});
            } else {
                gfx::FontSpec f;
                f.face = "Segoe UI";
                f.size = 9;
                cv.set_font(f);
                cv.draw_text(text::kNoPreview, gfx::Rect{ 8, std::max(0, h / 2 - 16), w - 16, h - std::max(0, h / 2 - 16) }, gfx::kAlignCenter | gfx::kWordWrap, gfx::Color(170, 170, 170));
            }
        }
        FrameRect(di->hDC, &r, (HBRUSH)GetStockObject(GRAY_BRUSH));
    }

    void refresh_mcp() {
        const bool was = m_updating;
        m_updating = true;
        check(m_mcpEnabled, m_model.pending().mcpEnabled);
        set_text(m_mcpStatus, m_model.mcp_status());
        set_text(m_mcpToken, m_model.mcp_token(m_reveal));
        SetWindowTextW(m_mcpEye, m_reveal ? L"\xED1A" : L"\xE890");
        TOOLINFOW ti = { sizeof(ti) };
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = m_pages[3];
        ti.uId = (UINT_PTR)m_mcpEye;
        const std::wstring tip = widen(m_reveal ? text::kMcpHideToken : text::kMcpShowToken);
        ti.lpszText = (LPWSTR)tip.c_str();
        SendMessageW(m_tooltip, TTM_DELTOOLW, 0, (LPARAM)&ti);
        SendMessageW(m_tooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
        fill_combo(m_mcpClient, m_model.mcp_client_labels(), m_model.mcp_client());
        SetWindowTextW(m_mcpPreview, crlf(m_model.mcp_command(m_reveal)).c_str());
        m_updating = was;
    }

    void refresh_code() {
        const bool was = m_updating;
        m_updating = true;
        fill_combo(m_file, m_model.file_labels(), m_model.file_index());
        show_code();
        m_updating = was;
    }

    void show_code() {
        const bool was = m_updating;
        m_updating = true;
        const bool any = m_model.file_index() >= 0;
        EnableWindow(m_file, any);
        SendMessageW(m_code, EM_SETREADONLY, !any, 0);
        SetWindowTextW(m_code, crlf(m_model.code()).c_str());
        SendMessageW(m_code, EM_EMPTYUNDOBUFFER, 0, 0);
        set_text(m_codeStatus, m_model.code_status());
        m_updating = was;
    }

    void changed() { m_callback->on_state_changed(); }

    void settings_changed() {
        m_model.set_hot_reload(checked(m_hotReload));
        m_model.set_scale_dpi(checked(m_scaleDpi));
        m_model.set_navidrome_library(checked(m_navidrome));
        m_model.set_verbose(checked(m_verbose));
        m_model.set_mcp_enabled(checked(m_mcpEnabled));
        changed();
    }

    template <class F> void template_action(F start) {
        service_ptr_t<PrefsInstance> self(this);
        start([self] {
            if (!self->m_wnd || !IsWindow(self->m_wnd)) return;
            self->m_model.templates_changed();
            self->refresh();
            self->changed();
        });
    }

    void on_command(WORD id, WORD code) {
        if (m_updating) return;
        switch (id) {
        case kIdHotReload: case kIdScaleDpi: case kIdNavidrome: case kIdVerbose: case kIdMcpEnabled:
            if (code == BN_CLICKED) settings_changed();
            break;
        case kIdFontFace: case kIdFontSize:
            if (code == EN_CHANGE && !m_updating) {
                m_model.set_font(narrow(get_text(m_fontFace)), narrow(get_text(m_fontSize)));
                changed();
            }
            break;
        case kIdTemplate:
            if (code == CBN_SELCHANGE) {
                m_model.set_template_index((int)SendMessageW(m_template, CB_GETCURSEL, 0, 0));
                refresh_preview();
                changed();
            }
            break;
        case kIdBrowse: if (code == BN_CLICKED) template_action([](std::function<void()> done) { web::choose_template(done); }); break;
        case kIdInstall: if (code == BN_CLICKED) template_action([](std::function<void()> done) { web::import_template(done); }); break;
        case kIdOpenFolder:
            if (code == BN_CLICKED) {
                const std::string dir = m_model.template_folder();
                web::reveal_path(dir.empty() ? web::templates_dir() : dir);
            }
            break;
        case kIdFile:
            if (code == CBN_SELCHANGE) {
                m_model.select_file((int)SendMessageW(m_file, CB_GETCURSEL, 0, 0));
                show_code();
            }
            break;
        case kIdCode:
            if (code == EN_CHANGE) {
                m_model.set_code(narrow(get_text(m_code)));
                changed();
            }
            break;
        case kIdSave:
            if (code == BN_CLICKED) {
                m_model.set_code(narrow(get_text(m_code)));
                m_model.save_code();
                set_text(m_codeStatus, m_model.code_status());
                changed();
            }
            break;
        case kIdRevert:
            if (code == BN_CLICKED) {
                m_model.revert_code();
                show_code();
                changed();
            }
            break;
        case kIdMcpEye:
            if (code == BN_CLICKED) {
                m_reveal = !m_reveal;
                refresh_mcp();
            }
            break;
        case kIdMcpNewToken:
            if (code == BN_CLICKED) {
                m_model.mcp_new_token();
                set_text(m_mcpMessage, "");
                refresh_mcp();
            }
            break;
        case kIdMcpClient:
            if (code == CBN_SELCHANGE) {
                m_model.set_mcp_client((int)SendMessageW(m_mcpClient, CB_GETCURSEL, 0, 0));
                set_text(m_mcpMessage, "");
                refresh_mcp();
            }
            break;
        case kIdMcpCopy:
            if (code == BN_CLICKED) {
                const bool ok = ui::copy_to_clipboard(m_model.mcp_command(true));
                set_text(m_mcpMessage, !ok ? text::kCopyFailed : m_model.pending().mcpEnabled ? text::kMcpCopied : text::kMcpOff);
            }
            break;
        case kIdCopyDiag:
            if (code == BN_CLICKED) set_text(m_diagStatus, ui::copy_to_clipboard(m_model.diagnostics()) ? text::kCopied : text::kCopyFailed);
            break;
        case kIdOpenLog:
            if (code == BN_CLICKED && !m_model.log_path().empty()) web::reveal_path(m_model.log_path());
            break;
        case kIdReport: if (code == BN_CLICKED) web::open_url(new_issue_url()); break;
        case kIdCheckUpdates: if (code == BN_CLICKED) pui::update::check_now(true); break;
        }
    }

    int text_height(HWND ctl, int width) const {
        const std::wstring t = get_text(ctl);
        if (t.empty() || width <= 0) return 0;
        HDC dc = GetDC(ctl);
        HGDIOBJ old = SelectObject(dc, m_font);
        RECT r = { 0, 0, width, 0 };
        DrawTextW(dc, t.c_str(), (int)t.size(), &r, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(ctl, dc);
        return r.bottom + 2;
    }

    void place_note(HWND ctl, int x, int& y, int width, int after = 10) {
        const int h = text_height(ctl, width);
        MoveWindow(ctl, x, y, width, h, TRUE);
        y += h + after;
    }

    void layout() {
        RECT rc;
        GetClientRect(m_wnd, &rc);
        const int lineH = 18, creditH = lineH * 3 + 8;
        rc.bottom = std::max(0, (int)rc.bottom - creditH);
        for (int i = 0; i < 3; ++i)
            MoveWindow(m_credit[i], 8, rc.bottom + 4 + i * lineH, std::max(0, (int)rc.right - 16), lineH, TRUE);
        MoveWindow(m_tab, 0, 0, rc.right, rc.bottom, TRUE);
        RECT disp = rc;
        TabCtrl_AdjustRect(m_tab, FALSE, &disp);
        for (HWND page : m_pages) MoveWindow(page, disp.left, disp.top, disp.right - disp.left, disp.bottom - disp.top, TRUE);

        const int pad = 8, rowH = 20, editH = 24, btnH = 26;
        GetClientRect(m_pages[0], &rc);
        const int width = std::max(0, (int)rc.right - pad * 2), noteX = pad + 18, noteW = std::max(0, width - 18);
        int y = pad;
        for (auto [box, note] : { std::pair{ m_hotReload, m_hotReloadNote }, std::pair{ m_scaleDpi, m_scaleDpiNote }, std::pair{ m_navidrome, m_navidromeNote } }) {
            MoveWindow(box, pad, y, width, rowH, TRUE);
            y += rowH + 2;
            place_note(note, noteX, y, noteW, 12);
        }
        MoveWindow(m_fontLabel, pad, y + 4, 90, rowH, TRUE);
        MoveWindow(m_fontFace, pad + 94, y, 200, editH, TRUE);
        MoveWindow(m_fontSizeLabel, pad + 304, y + 4, 40, rowH, TRUE);
        MoveWindow(m_fontSize, pad + 346, y, 50, editH, TRUE);
        y += editH + 4;
        place_note(m_fontNote, noteX, y, noteW, 12);

        y = pad;
        MoveWindow(m_templateLabel, pad, y + 4, 70, rowH, TRUE);
        MoveWindow(m_template, pad + 74, y, std::min(360, std::max(0, width - 74)), 300, TRUE);
        y += editH + 10;
        int x = pad;
        for (HWND b : { m_browse, m_install, m_openFolder }) {
            MoveWindow(b, x, y, 150, btnH, TRUE);
            x += 158;
        }
        y += btnH + 12;
        place_note(m_templateNote, pad, y, width);
        const int imageH = std::max(0, std::min({ (int)rc.bottom - y - pad, 300, width * 5 / 8 }));
        MoveWindow(m_preview, pad, y, imageH * 8 / 5, imageH, TRUE);

        y = pad;
        MoveWindow(m_fileLabel, pad, y + 4, 40, rowH, TRUE);
        MoveWindow(m_file, pad + 44, y, std::max(0, width - 44), 400, TRUE);
        y += editH + 6;
        const int noteH = text_height(m_codeNote, width);
        const int codeH = std::max(60, (int)rc.bottom - y - pad - btnH - 8 - noteH - 6);
        MoveWindow(m_code, pad, y, width, codeH, TRUE);
        y += codeH + 8;
        MoveWindow(m_save, pad, y, 90, btnH, TRUE);
        MoveWindow(m_revert, pad + 98, y, 90, btnH, TRUE);
        MoveWindow(m_codeStatus, pad + 198, y + 5, std::max(0, width - 198), rowH, TRUE);
        y += btnH + 6;
        MoveWindow(m_codeNote, pad, y, width, noteH, TRUE);

        y = pad;
        MoveWindow(m_mcpEnabled, pad, y, width, rowH, TRUE);
        y += rowH + 2;
        place_note(m_mcpNote, noteX, y, noteW, 12);
        const int labelW = 60, fieldX = pad + labelW + 4, fieldW = std::max(0, width - labelW - 4);
        MoveWindow(m_mcpStatusLabel, pad, y + 2, labelW, rowH, TRUE);
        MoveWindow(m_mcpStatus, fieldX, y + 2, fieldW, rowH, TRUE);
        y += rowH + 8;
        MoveWindow(m_mcpTokenLabel, pad, y + 4, labelW, rowH, TRUE);
        const int tokenW = std::max(0, std::min(330, fieldW - 34 - 8 - 110 - 8));
        MoveWindow(m_mcpToken, fieldX, y, tokenW, editH, TRUE);
        MoveWindow(m_mcpEye, fieldX + tokenW + 6, y - 1, 34, btnH, TRUE);
        MoveWindow(m_mcpNewToken, fieldX + tokenW + 46, y - 1, 110, btnH, TRUE);
        y += btnH + 8;
        MoveWindow(m_mcpClientLabel, pad, y + 4, labelW, rowH, TRUE);
        const int clientW = std::max(0, std::min(360, fieldW - 140 - 8));
        MoveWindow(m_mcpClient, fieldX, y, clientW, 300, TRUE);
        MoveWindow(m_mcpCopy, fieldX + clientW + 8, y - 1, 140, btnH, TRUE);
        y += btnH + 8;
        const int previewH = std::max(60, std::min(140, (int)rc.bottom - y - pad - rowH - 8));
        MoveWindow(m_mcpPreview, pad, y, width, previewH, TRUE);
        y += previewH + 6;
        MoveWindow(m_mcpMessage, pad, y, width, rowH, TRUE);

        y = pad;
        place_note(m_diagNote, pad, y, width, 12);
        MoveWindow(m_verbose, pad, y, width, rowH, TRUE);
        y += rowH + 2;
        place_note(m_verboseNote, noteX, y, noteW, 12);
        x = pad;
        for (HWND b : { m_copyDiag, m_openLog, m_report }) {
            MoveWindow(b, x, y, 140, btnH, TRUE);
            x += 148;
        }
        y += btnH + 8;
        MoveWindow(m_updates, pad, y, 160, btnH, TRUE);
        y += btnH + 8;
        MoveWindow(m_diagStatus, pad, y, width, rowH, TRUE);
        y += rowH + 6;
        MoveWindow(m_logPath, pad, y, width, rowH, TRUE);
    }

    static LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
        PrefsInstance* self = reinterpret_cast<PrefsInstance*>(GetWindowLongPtrW(wnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = reinterpret_cast<PrefsInstance*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(wnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        const bool isRoot = self && wnd == self->m_wnd;
        switch (msg) {
        case WM_CREATE:
            if (self && !self->m_tab) {
                self->m_wnd = wnd;
                self->create_controls(wnd);
            }
            return 0;
        case WM_SIZE:
            if (isRoot) self->layout();
            return 0;
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(wnd, &rc);
            FillRect((HDC)wp, &rc, dark::palette(self && self->m_dark).bgBrush);
            return 1;
        }
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: {
            const bool gray = self && std::find(std::begin(self->m_credit), std::end(self->m_credit), (HWND)lp) != std::end(self->m_credit);
            if (self && self->m_dark) return dark::ctl_color(msg, (HDC)wp, gray);
            if (gray) {
                SetTextColor((HDC)wp, GetSysColor(COLOR_GRAYTEXT));
                SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
                return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
            }
            break;
        }
        case WM_NOTIFY:
            if (self && reinterpret_cast<NMHDR*>(lp)->idFrom == kIdTab && reinterpret_cast<NMHDR*>(lp)->code == TCN_SELCHANGE) {
                const int sel = TabCtrl_GetCurSel(self->m_tab);
                for (int i = 0; i < kPages; ++i) ShowWindow(self->m_pages[i], i == sel ? SW_SHOW : SW_HIDE);
                if (sel == 1) self->refresh_preview();
                return 0;
            }
            break;
        case WM_DRAWITEM:
            if (self && wp == kIdPreview) {
                self->draw_preview(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
                return TRUE;
            }
            break;
        case WM_COMMAND:
            if (self) self->on_command(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_DESTROY:
            if (isRoot) {
                self->m_wnd = nullptr;
                if (self->m_font) DeleteObject(self->m_font);
                if (self->m_monoFont) DeleteObject(self->m_monoFont);
                if (self->m_iconFont) DeleteObject(self->m_iconFont);
                if (self->m_tooltip) DestroyWindow(self->m_tooltip);
                self->m_font = self->m_monoFont = self->m_iconFont = nullptr;
                self->m_tooltip = nullptr;
            }
            return 0;
        }
        return DefWindowProcW(wnd, msg, wp, lp);
    }

    PrefsModel m_model{ prefs_backend() };
    bool m_updating = false;
    bool m_dark = false;
    HWND m_wnd = nullptr, m_tab = nullptr, m_credit[3] = {};
    HWND m_pages[kPages] = {};
    HWND m_fontLabel = nullptr, m_fontFace = nullptr, m_fontSizeLabel = nullptr, m_fontSize = nullptr, m_fontNote = nullptr;
    HWND m_hotReload = nullptr, m_hotReloadNote = nullptr, m_scaleDpi = nullptr, m_scaleDpiNote = nullptr, m_navidrome = nullptr, m_navidromeNote = nullptr;
    HWND m_templateLabel = nullptr, m_template = nullptr, m_browse = nullptr, m_install = nullptr, m_openFolder = nullptr, m_templateNote = nullptr,
         m_preview = nullptr;
    pui::gfx::ImagePtr m_previewImage;
    HWND m_fileLabel = nullptr, m_file = nullptr, m_code = nullptr, m_save = nullptr, m_revert = nullptr, m_codeStatus = nullptr, m_codeNote = nullptr;
    HWND m_mcpEnabled = nullptr, m_mcpNote = nullptr, m_mcpStatusLabel = nullptr, m_mcpStatus = nullptr, m_mcpTokenLabel = nullptr, m_mcpToken = nullptr,
         m_mcpEye = nullptr, m_mcpNewToken = nullptr, m_mcpClientLabel = nullptr, m_mcpClient = nullptr, m_mcpCopy = nullptr, m_mcpPreview = nullptr,
         m_mcpMessage = nullptr, m_tooltip = nullptr;
    bool m_reveal = false;
    HWND m_diagNote = nullptr, m_verbose = nullptr, m_verboseNote = nullptr, m_copyDiag = nullptr, m_openLog = nullptr, m_report = nullptr, m_updates = nullptr,
         m_diagStatus = nullptr, m_logPath = nullptr;
    HFONT m_font = nullptr, m_monoFont = nullptr, m_iconFont = nullptr;
    const preferences_page_callback::ptr m_callback;
};

class PrefsPage : public preferences_page_v3 {
public:
    const char* get_name() override { return "JS Panel"; }
    GUID get_guid() override { return prefs_page_guid(); }
    GUID get_parent_guid() override { return preferences_page::guid_display; }
    preferences_page_instance::ptr instantiate(fb2k::hwnd_t parent, preferences_page_callback::ptr callback) override {
        return new service_impl_t<PrefsInstance>(parent, callback);
    }
};

preferences_page_factory_t<PrefsPage> g_prefs_page_factory;

}

}
