#include "../fb2k.h"
#include "settings.h"
#include "diagnostics.h"
#include "fs_util.h"
#include "js_api_util.h"
#include "log.h"
#include "../mcp/mcp_tools.h"
#include "panel.h"
#include "platform.h"
#include "../web/host.h"
#include "update/updater.h"
#include "gfx/font_fallback.h"

namespace jsp {

namespace {

constexpr GUID kVerboseGuid = { 0xBBE2ECF8, 0x9204, 0x42D9, { 0xA7, 0xF1, 0x0D, 0x52, 0x93, 0xB9, 0x50, 0x80 } };
constexpr GUID kMenuGroupGuid = { 0xDF1018F2, 0x36D7, 0x4DF9, { 0xAE, 0xC4, 0xB3, 0xC5, 0x55, 0x79, 0x44, 0x53 } };
constexpr GUID kVerboseCmdGuid = { 0x10914481, 0xB7F2, 0x4A6E, { 0xB1, 0x84, 0x42, 0x29, 0xD5, 0x1B, 0x66, 0xB5 } };
constexpr GUID kCopyDiagCmdGuid = { 0x48994873, 0x45A0, 0x483C, { 0xBA, 0xD1, 0x2D, 0xB0, 0xF5, 0x87, 0xFE, 0x6F } };
constexpr GUID kNavidromeLibraryGuid = { 0x7E1C5A39, 0x2B64, 0x4F0D, { 0x8C, 0x51, 0xA9, 0x3E, 0x06, 0xD2, 0x4B, 0x17 } };
constexpr GUID kNavidromeLibraryCmdGuid = { 0x91D4E6A2, 0x5C83, 0x4B7E, { 0xB0, 0x2F, 0x6A, 0x18, 0xC9, 0x3D, 0x75, 0xE4 } };
constexpr GUID kScriptCommandsGuid = { 0xAD1F2B8C, 0x9666, 0x4E65, { 0x93, 0xC7, 0xD8, 0xDB, 0x58, 0xBC, 0xCB, 0x8E } };
constexpr GUID kHotReloadGuid = { 0x3E9A7C21, 0x5B04, 0x4D8F, { 0x9A, 0x61, 0x2C, 0x7E, 0x40, 0xB3, 0x18, 0xD5 } };
constexpr GUID kHotReloadCmdGuid = { 0x6F2D8B40, 0x91C3, 0x4E57, { 0xB2, 0x0A, 0x7D, 0x35, 0xE9, 0x46, 0x0C, 0x81 } };
constexpr GUID kScaleDpiGuid = { 0x5C2E9B71, 0x0A4D, 0x4F36, { 0x8E, 0x13, 0xB7, 0x62, 0xD9, 0x04, 0x3A, 0xC8 } };
constexpr GUID kScaleDpiCmdGuid = { 0xA3F07D52, 0x6E19, 0x4B8C, { 0x95, 0x2D, 0x41, 0xC8, 0x7B, 0xE6, 0x10, 0x9F } };
constexpr GUID kTypingsCmdGuid = { 0x8B41D2E7, 0x3F06, 0x4C9A, { 0xB7, 0x5E, 0x12, 0xA8, 0x6D, 0xF3, 0x09, 0x4C } };
constexpr GUID kMcpGroupGuid = { 0x47A2C9E5, 0x1B86, 0x4D3F, { 0x8E, 0x07, 0x92, 0x6C, 0xF1, 0x3A, 0x58, 0xB4 } };
constexpr GUID kWebTemplateCmdGuid = { 0x5F81C3A6, 0x2E47, 0x4D19, { 0x9B, 0x6A, 0x83, 0x0D, 0xF4, 0x27, 0xC5, 0x1E } };
constexpr GUID kWebImportCmdGuid = { 0x1C94E7B2, 0x8A35, 0x4F60, { 0xA7, 0x2D, 0x5E, 0x19, 0xB3, 0x06, 0xC8, 0x4F } };
constexpr GUID kPrefsCmdGuid = { 0x2A6E4F91, 0xC7B3, 0x4D08, { 0x9E, 0x52, 0x1F, 0x8D, 0x63, 0xA0, 0xB7, 0x4C } };
constexpr GUID kPanelFontsGuid = { 0x805DA140, 0xA5DF, 0x4406, { 0xAC, 0xDB, 0x80, 0x68, 0xD8, 0xD0, 0x7D, 0x54 } };
constexpr GUID kDefaultFontFaceGuid = { 0x3B7D2E58, 0x91A4, 0x4C6F, { 0xA2, 0x0E, 0x5D, 0x83, 0xC1, 0x47, 0xF9, 0x26 } };
constexpr GUID kDefaultFontSizeGuid = { 0xC4E81F09, 0x6B3D, 0x4A72, { 0x8F, 0x15, 0x2E, 0x94, 0xD7, 0x60, 0xA3, 0xB8 } };
constexpr GUID kDefaultScriptGuid = { 0x4876F6EE, 0xF0D3, 0x47D7, { 0xBF, 0xA4, 0x58, 0xD6, 0x77, 0xFC, 0x9A, 0xDF } };

cfg_bool cfg_verbose(kVerboseGuid, false);
cfg_string cfg_default_script(kDefaultScriptGuid, "");
cfg_bool cfg_navidrome_library(kNavidromeLibraryGuid, true);
cfg_bool cfg_hot_reload(kHotReloadGuid, true);
cfg_bool cfg_scale_dpi(kScaleDpiGuid, false);
cfg_string cfg_panel_fonts(kPanelFontsGuid, "");
cfg_string cfg_default_font_face(kDefaultFontFaceGuid, "");
cfg_int cfg_default_font_size(kDefaultFontSizeGuid, 0);

#ifdef _WIN32
constexpr bool kCaselessPaths = true;
#else
constexpr bool kCaselessPaths = false;
#endif

mainmenu_group_popup_factory g_group(kMenuGroupGuid, mainmenu_groups::view, mainmenu_commands::sort_priority_dontcare,
                                     "JS Panel");

mainmenu_group_popup_factory g_scriptGroup(kScriptCommandsGuid, kMenuGroupGuid, mainmenu_commands::sort_priority_base,
                                           "Script commands");

mainmenu_group_popup_factory g_mcpGroup(kMcpGroupGuid, kMenuGroupGuid, mainmenu_commands::sort_priority_dontcare, "MCP server");

class McpCommands : public mainmenu_commands {
public:
    enum { kEnabled, kCopySetup, kNewToken, kCount };
    t_uint32 get_command_count() override { return kCount; }
    GUID get_command(t_uint32 i) override {
        GUID g = { 0x9C51E7B3, 0x4F28, 0x4A0D, { 0xB6, 0x1E, 0x73, 0xD0, 0x2A, 0x95, 0xC4, 0x60 } };
        g.Data4[7] = (unsigned char)(g.Data4[7] + i);
        return g;
    }
    void get_name(t_uint32 i, pfc::string_base& out) override {
        out = i == kEnabled ? "Enabled" : i == kCopySetup ? "Copy client setup" : "New token";
    }
    bool get_description(t_uint32 i, pfc::string_base& out) override {
        out = i == kEnabled ? "Serve the Model Context Protocol on 127.0.0.1 so AI assistants can read, write, run and screenshot the panels' scripts (token required)."
            : i == kCopySetup ? "Copy the server's URL, token and the configuration for Claude Code, Claude Desktop, Cursor and VS Code."
                              : "Replace the token; clients using the old one are refused.";
        return true;
    }
    GUID get_parent() override { return kMcpGroupGuid; }
    bool get_display(t_uint32 i, pfc::string_base& text, t_uint32& flags) override {
        get_name(i, text);
        flags = i == kEnabled && mcp_enabled() ? flag_checked : 0;
        return true;
    }
    void execute(t_uint32 i, service_ptr_t<service_base>) override {
        if (i == kEnabled) {
            set_mcp_enabled(!mcp_enabled());
            const std::string msg = mcp_enabled() ? "The MCP server is " + mcp_status() + ".\n\nUse View > JS Panel > MCP server > Copy client setup to connect an AI assistant."
                                                  : std::string("The MCP server is off.");
            popup_message::g_show(msg.c_str(), "JS Panel");
            return;
        }
        if (i == kNewToken) mcp_new_token();
        if (mcp_status().rfind("listening", 0) != 0) {
            popup_message::g_show(("The MCP server is " + mcp_status() + ". Turn it on with View > JS Panel > MCP server > Enabled.").c_str(), "JS Panel");
            return;
        }
        const std::string setup = mcp_setup_text();
        const bool ok = ui::copy_to_clipboard(setup);
        popup_message::g_show(((ok ? std::string("Copied to the clipboard:\n\n") : std::string("Couldn't copy to the clipboard:\n\n")) + setup).c_str(), "JS Panel");
    }
};
FB2K_SERVICE_FACTORY(McpCommands);

class ScriptCommands : public mainmenu_commands {
public:
    static constexpr t_uint32 kCount = 10;
    t_uint32 get_command_count() override { return kCount; }
    GUID get_command(t_uint32 i) override {
        GUID g = { 0xD62DE1D6, 0x6729, 0x4ACD, { 0x92, 0x6B, 0x59, 0x74, 0x10, 0x99, 0x23, 0x5F } };
        g.Data4[7] = (unsigned char)(g.Data4[7] + i);
        return g;
    }
    void get_name(t_uint32 i, pfc::string_base& out) override { out = pfc::format("Script command ", i + 1); }
    bool get_description(t_uint32 i, pfc::string_base& out) override {
        out = pfc::format("Calls on_main_menu(", i + 1, ") in every JS Panel.");
        return true;
    }
    GUID get_parent() override { return kScriptCommandsGuid; }
    void execute(t_uint32 i, service_ptr_t<service_base>) override { Panel::broadcast("on_main_menu", { (int)i + 1 }); }
};
FB2K_SERVICE_FACTORY(ScriptCommands);

class PanelCommandNode : public mainmenu_node_command {
public:
    PanelCommandNode(Panel* panel, int id, const std::string& label, const MenuCommand& cmd) : m_panel(panel), m_id(id), m_cmd(cmd) {
        const auto g = menu_command_guid(label, id);
        memcpy(&m_guid, g.data(), sizeof m_guid);
    }
    void get_display(pfc::string_base& text, t_uint32& flags) override {
        text = m_cmd.name.c_str();
        flags = 0;
    }
    void execute(service_ptr_t<service_base>) override {
        for (Panel* p : Panel::live())
            if (p == m_panel) p->post("on_main_menu_dynamic", { m_id });
    }
    GUID get_guid() override { return m_guid; }
    bool get_description(pfc::string_base& out) override {
        out = m_cmd.description.c_str();
        return !m_cmd.description.empty();
    }

private:
    Panel* m_panel;
    int m_id;
    MenuCommand m_cmd;
    GUID m_guid{};
};

class MenuGroupNode : public mainmenu_node_group {
public:
    explicit MenuGroupNode(std::string name) : m_name(std::move(name)) {}
    void get_display(pfc::string_base& text, t_uint32& flags) override {
        text = m_name.c_str();
        flags = 0;
    }
    t_size get_children_count() override { return m_children.size(); }
    mainmenu_node::ptr get_child(t_size i) override { return m_children[i]; }
    std::vector<mainmenu_node::ptr> m_children;

private:
    std::string m_name;
};

class PanelCommands : public mainmenu_commands_v2 {
public:
    t_uint32 get_command_count() override { return 1; }
    GUID get_command(t_uint32) override { return { 0x2C7B9E14, 0x8D3A, 0x4F61, { 0xA5, 0x0E, 0x93, 0x1B, 0x6C, 0xD7, 0x42, 0xF8 } }; }
    void get_name(t_uint32, pfc::string_base& out) override { out = "Panel commands"; }
    bool get_description(t_uint32, pfc::string_base& out) override {
        out = "Commands the panels' scripts add with fb.RegisterMainMenuCommand.";
        return true;
    }
    GUID get_parent() override { return kMenuGroupGuid; }
    bool get_display(t_uint32 i, pfc::string_base& text, t_uint32& flags) override {
        get_name(i, text);
        flags = 0;
        for (Panel* p : Panel::live())
            if (!p->menu_commands().empty()) return true;
        return false;
    }
    void execute(t_uint32, service_ptr_t<service_base>) override {}
    bool is_command_dynamic(t_uint32) override { return true; }
    mainmenu_node::ptr dynamic_instantiate(t_uint32) override {
        auto root = fb2k::service_new<MenuGroupNode>("Panel commands");
        std::map<std::string, int> seen;
        for (Panel* p : Panel::live()) {
            const auto cmds = p->menu_commands();
            if (cmds.empty()) continue;
            std::string label = p->menu_label();
            if (const int n = ++seen[label]; n > 1) label += " (" + std::to_string(n) + ")";
            auto group = fb2k::service_new<MenuGroupNode>(label);
            for (const auto& [id, cmd] : cmds) group->m_children.push_back(fb2k::service_new<PanelCommandNode>(p, id, label, cmd));
            root->m_children.push_back(group);
        }
        return root;
    }
};
FB2K_SERVICE_FACTORY(PanelCommands);

void write_typings() {
    const std::string dir = profile_dir() + "foo_js_panel" + kPathSep + "typings" + kPathSep;
    std::error_code ec;
    std::filesystem::create_directories(fs_path(dir), ec);
    const std::string text = api_typings(), config = dir + "jsconfig.json";
    bool ok = !text.empty() && write_file(dir + "jsp.d.ts", text);
    if (ok && !std::filesystem::exists(fs_path(config), ec))
        ok = write_file(config, "{\n    \"compilerOptions\": { \"checkJs\": false, \"lib\": [\"es2023\"], \"module\": \"es2022\", \"target\": \"es2022\" },\n"
                                "    \"include\": [\"jsp.d.ts\", \"../**/*.js\"]\n}\n");
    const std::string msg = ok ? "Wrote the JS Panel API typings to\n" + dir + "jsp.d.ts\n\nOpen your scripts' folder in VS Code with a jsconfig.json that includes that file (the one written next to it covers the foo_js_panel folder), or add\n/// <reference path=\"" + dir + "jsp.d.ts\" />\nat the top of a script."
                               : "Couldn't write the typings to " + dir;
    if (ok) log::info("settings", "typings written to " + dir);
    else log::warn("settings", "couldn't write typings to " + dir);
    popup_message::g_show(msg.c_str(), "JS Panel");
}

class JsPanelMenu : public mainmenu_commands {
public:
    enum { kPrefs, kVerbose, kNavidromeLibrary, kHotReload, kScaleDpi, kCopyDiagnostics, kTypings, kWebTemplate, kWebImport, kCount };
    t_uint32 get_command_count() override { return kCount; }
    GUID get_command(t_uint32 i) override {
        return i == kPrefs ? kPrefsCmdGuid : i == kVerbose ? kVerboseCmdGuid : i == kNavidromeLibrary ? kNavidromeLibraryCmdGuid : i == kHotReload ? kHotReloadCmdGuid
             : i == kScaleDpi ? kScaleDpiCmdGuid : i == kTypings ? kTypingsCmdGuid : i == kWebTemplate ? kWebTemplateCmdGuid : i == kWebImport ? kWebImportCmdGuid : kCopyDiagCmdGuid;
    }
    void get_name(t_uint32 i, pfc::string_base& out) override {
        out = i == kPrefs ? "Preferences..." : i == kVerbose ? "Verbose logging" : i == kNavidromeLibrary ? "Navidrome tracks in the library"
            : i == kHotReload ? "Reload scripts when their files change"
            : i == kScaleDpi ? "Scale scripts with the display DPI" : i == kTypings ? "Write API typings for code editors"
            : i == kWebTemplate ? "Web UI template..." : i == kWebImport ? "Install Web UI template..." : "Copy diagnostics";
    }
    bool get_description(t_uint32 i, pfc::string_base& out) override {
        out = i == kPrefs ? "Open JS Panel's page in Preferences: settings, the Web UI template, and an editor for the template's and the open panels' files."
            : i == kVerbose ? "Write INFO lines to foo_js_panel.log in the profile folder."
            : i == kNavidromeLibrary ? "Scripts see foo_navidrome's tracks in fb.GetLibraryItems(), next to the Media Library (applies on restart)."
            : i == kHotReload ? "A panel reloads when its script or a file it includes is saved, from any editor."
            : i == kScaleDpi ? "window.DPI and the AppliedDPI registry value report the display's DPI instead of 96, so scripts that scale by them (JScript Panel 3) size their fonts for the display."
            : i == kWebTemplate ? "Choose the folder the Web UI user interface loads (a foo_ui_webview2 template such as Gatefold, with an index.html)."
            : i == kWebImport ? "Install a Web UI template from its .zip (such as Gatefold's gatefold-theme zip) into webview-ui in the profile and make it the one the Web UI loads."
            : i == kTypings ? "Write jsp.d.ts (every object, class and jsp:ui) and a jsconfig.json to foo_js_panel/typings in the profile, for autocompletion in VS Code and other editors."
                              : "Copy a redacted report (versions, panels, recent log) to paste into a bug report.";
        return true;
    }
    GUID get_parent() override { return kMenuGroupGuid; }
    bool get_display(t_uint32 i, pfc::string_base& text, t_uint32& flags) override {
        get_name(i, text);
        flags = (i == kVerbose && verbose_logging()) || (i == kNavidromeLibrary && navidrome_in_library()) || (i == kHotReload && hot_reload()) ||
                        (i == kScaleDpi && scale_dpi())
                    ? flag_checked : 0;
        return true;
    }
    void execute(t_uint32 i, service_ptr_t<service_base>) override {
        if (i == kPrefs) {
            show_preferences();
            return;
        }
        if (i == kVerbose) {
            set_verbose_logging(!verbose_logging());
            return;
        }
        if (i == kNavidromeLibrary) {
            set_navidrome_in_library(!navidrome_in_library());
            return;
        }
        if (i == kHotReload) {
            set_hot_reload(!hot_reload());
            return;
        }
        if (i == kScaleDpi) {
            set_scale_dpi(!scale_dpi());
            return;
        }
        if (i == kTypings) {
            write_typings();
            return;
        }
        if (i == kWebTemplate) {
            web::choose_template();
            return;
        }
        if (i == kWebImport) {
            web::import_template();
            return;
        }
        const bool ok = ui::copy_to_clipboard(collect_diagnostics());
        const std::string msg = ok ? "The diagnostics report is on the clipboard. Paste it into a bug report:\n" +
                                         new_issue_url()
                                   : std::string("Couldn't copy to the clipboard.");
        popup_message::g_show(msg.c_str(), "JS Panel");
    }
};
FB2K_SERVICE_FACTORY(JsPanelMenu);

}

bool verbose_logging() { return cfg_verbose.get(); }

bool navidrome_in_library() { return cfg_navidrome_library.get(); }

void set_navidrome_in_library(bool on) { cfg_navidrome_library = on; }

bool hot_reload() { return cfg_hot_reload.get(); }

void set_hot_reload(bool on) { cfg_hot_reload = on; }

bool scale_dpi() { return cfg_scale_dpi.get(); }

void set_scale_dpi(bool on) {
    if (cfg_scale_dpi.get() == on) return;
    cfg_scale_dpi = on;
    for (Panel* p : Panel::live()) p->reload_script();
}

std::string profile_dir() {
    std::string p = filesystem::g_get_native_path(core_api::get_profile_path()).c_str();
    if (!p.empty() && p.back() != kPathSep) p += kPathSep;
    return p;
}

std::string stored_script_path(const std::string& path) { return portable_path(path, profile_dir(), kCaselessPaths); }

std::string script_from_stored(const std::string& stored) { return expand_portable_path(stored, profile_dir(), kPathSep); }

std::string default_script() { return script_from_stored(cfg_default_script.get().c_str()); }

void set_default_script(const std::string& path) { cfg_default_script = stored_script_path(path).c_str(); }

std::string default_font_face() { return cfg_default_font_face.get().c_str(); }

int default_font_size() { return (int)cfg_default_font_size.get(); }

void apply_default_font() {
    const std::string face = default_font_face();
    pui::gfx::set_default_face(face.empty() ? ui::system_font_face() : face);
}

void set_default_font(const std::string& face, int size) {
    if (face == default_font_face() && size == default_font_size()) return;
    cfg_default_font_face = face.c_str();
    cfg_default_font_size = size;
    apply_default_font();
    log::info("settings", "default font: " + (face.empty() ? std::string("foobar2000's") : face) + (size > 0 ? ", " + std::to_string(size) + " pt" : ""));
    for (Panel* p : Panel::live()) p->reload_script();
}

std::string panel_font(const std::string& path) { return keyed_line(cfg_panel_fonts.get().c_str(), stored_script_path(path)); }

void set_panel_font(const std::string& path, const std::string& spec) {
    const std::string key = stored_script_path(path);
    if (keyed_line(cfg_panel_fonts.get().c_str(), key) == spec) return;
    cfg_panel_fonts = set_keyed_line(cfg_panel_fonts.get().c_str(), key, spec).c_str();
    log::info("settings", "panel font of " + (path.empty() ? std::string("the built-in sample") : path) + ": " + (spec.empty() ? "reset" : spec));
    for (Panel* p : Panel::live())
        if (stored_script_path(p->script_path()) == key) p->reload_script();
}

void keep_original(const std::string& path) {
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(fs_path(path), ec)) return;
    const std::string dir = profile_dir() + "foo_js_panel" + kPathSep + "backups" + kPathSep;
    char hash[20];
    std::snprintf(hash, sizeof hash, "%016llx", fnv1a(path));
    const std::string target = dir + fs_utf8(fs_path(path).filename()) + "." + hash + ".orig";
    if (std::filesystem::exists(fs_path(target), ec)) return;
    std::filesystem::create_directories(fs_path(dir), ec);
    if (write_file(target, read_file(path))) log::info("settings", "kept the original of " + path + " as " + target);
}

void set_verbose_logging(bool on) {
    cfg_verbose = on;
    log::Logger::get().set_verbose(on);
    log::note("env", std::string("verbose logging ") + (on ? "on" : "off"));
}

}

const pui::update::Host& pui::update::host() {
    static const Host h{
        "foo_js_panel",
        jsp::kMenuGroupGuid,
        { 0x7718ce34, 0x6553, 0x48b5, { 0x9b, 0x34, 0xee, 0x4b, 0xae, 0xba, 0x4a, 0x21 } },
        { 0xcd9ee40e, 0x8e14, 0x4c18, { 0xb3, 0x24, 0x2e, 0xc2, 0x9e, 0x05, 0xd4, 0x28 } },
        nullptr,
        [](bool warning, const std::string& m) { warning ? jsp::log::warn("update", m) : jsp::log::info("update", m); },
    };
    return h;
}
