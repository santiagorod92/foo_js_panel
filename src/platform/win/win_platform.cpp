#include "win_sdk.h"
#include <shellapi.h>
#include <cmath>
#include <cstdlib>
#include "platform/win/gdi_canvas.h"
#include "../../core/platform.h"
#include "../../core/js_engine.h"

namespace jsp::ui {

namespace {

std::wstring widen(const std::string& s) { return std::wstring(pfc::stringcvt::string_wide_from_utf8(s.c_str())); }
std::string narrow(const wchar_t* s) { return std::string(pfc::stringcvt::string_utf8_from_wide(s)); }

bool system_logfont(LOGFONTW& lf) {
    if (auto ui = ui_config_manager::tryGet(); ui.is_valid())
        if (HFONT f = ui->query_font(ui_font_default); f && GetObjectW(f, sizeof lf, &lf)) return true;
    NONCLIENTMETRICSW m{};
    m.cbSize = sizeof m;
    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0)) return false;
    lf = m.lfMessageFont;
    return true;
}

}

std::string system_font_face() {
    LOGFONTW lf{};
    return system_logfont(lf) ? narrow(lf.lfFaceName) : std::string();
}

float system_font_px() {
    LOGFONTW lf{};
    if (!system_logfont(lf) || !lf.lfHeight) return 12;
    HDC dc = GetDC(nullptr);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return (float)std::lround(std::abs(lf.lfHeight) * 96.0 / (dpi > 0 ? dpi : 96));
}

std::string os_version() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))))
            if (fn(&v) == 0)
                return std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." +
                       std::to_string(v.dwBuildNumber);
    return "unknown";
}

std::string wine_version() {
    using WineVersionFn = const char* (*)();
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (auto fn = reinterpret_cast<WineVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "wine_get_version"))))
            if (const char* v = fn()) return v;
    return {};
}

std::string home_dir() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? narrow(buf) : std::string();
}

std::string app_dir() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    std::string path = narrow(buf);
    return path.substr(0, path.find_last_of('\\') + 1);
}

std::string clipboard_text() {
    if (!OpenClipboard(nullptr)) return {};
    std::string out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* w = static_cast<const wchar_t*>(GlobalLock(h))) {
            out = narrow(w);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

bool shell_run(const std::string& command) {
    std::string cmd = command;
    while (!cmd.empty() && cmd.front() == ' ') cmd.erase(0, 1);
    std::string file, params;
    if (!cmd.empty() && cmd.front() == '"') {
        const auto end = cmd.find('"', 1);
        file = cmd.substr(1, end == std::string::npos ? std::string::npos : end - 1);
        if (end != std::string::npos) params = cmd.substr(end + 1);
    } else if (GetFileAttributesW(widen(cmd).c_str()) != INVALID_FILE_ATTRIBUTES || cmd.find("://") != std::string::npos) {
        file = cmd;
    } else {
        const auto sp = cmd.find(' ');
        file = cmd.substr(0, sp);
        if (sp != std::string::npos) params = cmd.substr(sp + 1);
    }
    while (!params.empty() && params.front() == ' ') params.erase(0, 1);
    if (file.empty()) return false;
    const auto r = (INT_PTR)ShellExecuteW(nullptr, L"open", widen(file).c_str(), params.empty() ? nullptr : widen(params).c_str(), nullptr, SW_SHOWNORMAL);
    return r > 32;
}

std::string map_chinese(const std::string& text, bool traditional) {
    const std::wstring w = widen(text);
    const DWORD flag = traditional ? LCMAP_TRADITIONAL_CHINESE : LCMAP_SIMPLIFIED_CHINESE;
    const int n = LCMapStringEx(L"zh-CN", flag, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr, 0);
    if (n <= 0) return text;
    std::wstring out((size_t)n, L'\0');
    if (LCMapStringEx(L"zh-CN", flag, w.c_str(), (int)w.size(), out.data(), n, nullptr, nullptr, 0) != n) return text;
    return narrow(out.c_str());
}

int system_metric(int index) { return GetSystemMetrics(index); }

bool move_to_trash(const std::string& path) {
    std::wstring from = widen(path);
    for (auto& c : from)
        if (c == L'/') c = L'\\';
    while (from.size() > 3 && from.back() == L'\\') from.pop_back();
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}

bool register_font(const std::string& path) { return AddFontResourceExW(widen(path).c_str(), FR_PRIVATE, nullptr) > 0; }

bool os_64bit() {
#ifdef _WIN64
    return true;
#else
    BOOL wow = FALSE;
    return IsWow64Process(GetCurrentProcess(), &wow) && wow;
#endif
}

bool copy_to_clipboard(const std::string& text) {
    const std::wstring w = widen(text);
    if (!OpenClipboard(nullptr)) return false;
    bool ok = false;
    EmptyClipboard();
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t))) {
        if (void* dst = GlobalLock(mem)) {
            memcpy(dst, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(mem);
            ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
        }
        if (!ok) GlobalFree(mem);
    }
    CloseClipboard();
    return ok;
}

}

namespace jsp {

namespace {

class GdiShutdown : public initquit {
public:
    void on_quit() override {
        jsp::clear_image_cache();
        pui::gfx::gdi_fonts_shutdown();
        pui::gfx::platform_images_shutdown();
    }
};
FB2K_SERVICE_FACTORY(GdiShutdown);

}

}
