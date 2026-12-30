#include "prefs_store.h"
#include "diagnostics.h"
#include "fs_util.h"
#include "log.h"
#include "panel.h"
#include "settings.h"
#include "platform.h"
#include <cmath>
#include "../mcp/mcp_tools.h"
#include "../web/host.h"

namespace jsp {

namespace {

class StoreBackend : public PrefsBackend {
public:
    PrefsSettings load() override {
        PrefsSettings s;
        s.hotReload = hot_reload();
        s.scaleDpi = scale_dpi();
        s.navidromeLibrary = navidrome_in_library();
        s.verbose = verbose_logging();
        s.mcpEnabled = mcp_enabled();
        s.webTemplate = web::chosen_template();
        s.fontFace = jsp::default_font_face();
        s.fontSize = jsp::default_font_size();
        return s;
    }

    void store(const PrefsSettings& now, const PrefsSettings& before) override {
        set_hot_reload(now.hotReload);
        set_navidrome_in_library(now.navidromeLibrary);
        set_scale_dpi(now.scaleDpi);
        if (now.verbose != before.verbose) set_verbose_logging(now.verbose);
        if (now.mcpEnabled != before.mcpEnabled) set_mcp_enabled(now.mcpEnabled);
        if (now.webTemplate != before.webTemplate) web::set_template(now.webTemplate);
        set_default_font(now.fontFace, now.fontSize);
    }

    std::string default_font_face() override { return ui::system_font_face(); }
    int default_font_size() override { return (int)std::lround(ui::system_font_px() * 72 / 96); }

    std::vector<std::string> templates() override { return web::installed_templates(); }
    std::string template_root() override { return web::template_root(); }
    std::string cached_preview(const std::string& templateDir) override {
        const std::string path = web::template_preview_path(templateDir);
        std::error_code ec;
        return std::filesystem::is_regular_file(fs_path(path), ec) ? path : std::string();
    }

    std::vector<std::pair<std::string, std::vector<std::string>>> panel_files() override {
        std::vector<std::pair<std::string, std::vector<std::string>>> out;
        for (Panel* p : Panel::live()) out.emplace_back(p->display_name(), p->source_files());
        return out;
    }

    std::string profile() override { return profile_dir(); }

    bool read(const std::string& path, std::string& bytes) override {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(fs_path(path), ec)) return false;
        bytes = read_file(path);
        return true;
    }

    bool write(const std::string& path, const std::string& bytes) override {
        keep_original(path);
        if (!write_file(path, bytes)) {
            log::warn("prefs", "couldn't write " + path);
            return false;
        }
        log::info("prefs", "saved " + path + " (" + std::to_string(bytes.size()) + " bytes)");
        for (Panel* p : Panel::using_file(path)) p->reload();
        web::reload_windows_for(path);
        return true;
    }

    std::string mcp_status() override {
        const std::string status = jsp::mcp_status();
        if (status == "off") return "The MCP server is off.";
        if (status.rfind("listening on ", 0) == 0) return "The MCP server is listening on " + status.substr(13) + ".";
        return "The MCP server couldn't start; see the log.";
    }
    std::string mcp_url() override { return jsp::mcp_url(); }
    std::string mcp_token() override { return jsp::mcp_token(); }
    void mcp_new_token() override { jsp::mcp_new_token(); }

    std::string diagnostics() override { return collect_diagnostics(); }
    std::string log_path() override { return log::Logger::get().path(); }
};

}

const GUID& prefs_page_guid() {
    static const GUID g = { 0x7D3B5A20, 0x4E81, 0x4C6F, { 0xA9, 0x14, 0x6B, 0xE2, 0x0F, 0x93, 0xD5, 0x38 } };
    return g;
}

void show_preferences() { ui_control::get()->show_preferences(prefs_page_guid()); }

PrefsBackend& prefs_backend() {
    static StoreBackend b;
    return b;
}

}
