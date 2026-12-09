#include "../fb2k.h"
#include "mcp_tools.h"
#include "../core/bundled_js.h"
#include "../core/diagnostics.h"
#include "../core/fs_util.h"
#include "../core/js_api_util.h"
#include "../core/log.h"
#include "mcp/mcp.h"
#include "mcp/mcp_files.h"
#include "mcp_web.h"
#include "../core/panel.h"
#include "../core/sample_script.h"
#include "../core/settings.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#if __has_include("version_generated.h")
#include "version_generated.h"
#endif
#ifndef JSP_VERSION
#define JSP_VERSION "0.0.0-dev"
#endif

namespace jsp {

namespace {

namespace mcp = pui::mcp;
using pui::mcp::Json;

constexpr GUID kMcpEnabledGuid = { 0x6D3B1F84, 0x2A7C, 0x4E19, { 0x9B, 0x52, 0xC1, 0x08, 0x7F, 0xE3, 0x4D, 0x26 } };
constexpr GUID kMcpTokenGuid = { 0x0E8C4A17, 0x93D2, 0x4B6F, { 0xA8, 0x3E, 0x5F, 0x21, 0xB9, 0x7C, 0x06, 0xD4 } };
constexpr int kFirstPort = 41750;
constexpr int kPortTries = 10;

cfg_bool cfg_mcp(kMcpEnabledGuid, false);
cfg_string cfg_mcp_token(kMcpTokenGuid, "");

mcp::Listener& listener() {
    static mcp::Listener l;
    return l;
}

std::atomic<bool> g_quitting{ false };
std::atomic<int> g_rejected{ 0 };

const char* const kInstructions =
    "JS Panel runs JavaScript panels in foobar2000 (QuickJS, ES2023) with the Spider Monkey Panel 1.6 API; "
    "JScript Panel 3 and WSH Panel Mod scripts run too. A panel is one script that draws itself and reacts to callbacks.\n"
    "Workflow: list_panels, then get_panel_script for the one to change. Read get_api_reference (topic 'guide' for "
    "callbacks and objects, 'typings' for every name) and get_samples for working examples. Write the script, check it "
    "with check_script, apply it with set_panel_script, then look at the result with screenshot_panel and get_console. "
    "send_mouse clicks or scrolls the panel to test interaction; evaluate runs JS in the panel's global scope "
    "(inspect state, call fb.* / plman.* to control foobar2000). read_log and get_diagnostics help with problems.\n"
    "Themes made of several files (include(), packages): list_panels gives each panel's files; read_file, search_files "
    "and edit_file (a unique old_text replaced, best for big files) work on them, and an edit reloads the panels that use "
    "the file and reports their status and console. Files can be read and written in the foobar2000 profile folder and "
    "in the folders of the open panels' scripts.\n"
    "Conventions: colours are ARGB numbers (0xFFRRGGBB, alpha first); draw only inside on_paint(gr); call "
    "window.Repaint() after state changes; fonts are gdi.Font(name, pixelSize, style); window.Width/Height are the "
    "panel's size, on_size() announces changes; settings live in window.GetProperty/SetProperty; include(path) loads "
    "other files. Callbacks are global functions (on_mouse_lbtn_up(x, y, mask), on_playback_new_track(handle), ...). "
    "A script error stops the panel and shows the message; one call may run 5 s at most. set_panel_script keeps a copy "
    "of the file it first overwrites in <profile>/foo_js_panel/backups.\n"
    "Web UI: when foobar2000's user interface is the Web UI (a web template such as Gatefold, or a foo_ui_webview2 theme, "
    "in <profile>/webview-ui/<name>/), list_web_windows gives its windows and the template folder. web_screenshot shows a "
    "page, web_evaluate runs JS in it (document, window.fb2k or window.gf), web_console reads its console and errors, "
    "web_call calls a Web UI method directly; get_api_reference topic 'web' lists them. The template's files are edited "
    "with read_file / edit_file / write_file, which reload its windows.";

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

std::string file_name(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

mcp::Result text(std::string s) { return { { mcp::Content::of_text(std::move(s)) }, false }; }

std::string panel_name(Panel* p) {
    std::string name = p->panels_ui_panel_name();
    if (name.empty()) name = p->menu_label();
    return name;
}

Json describe(Panel* p, int id) {
    const PanelInfo info = p->info();
    Json missing = Json::array(), files = Json::array();
    for (const auto& m : info.missing) missing.push(m);
    for (const auto& f : p->source_files()) files.push(f);
    return Json::object()
        .set("id", id)
        .set("name", panel_name(p))
        .set("window_name", p->menu_label())
        .set("script", p->script_path().empty() ? std::string("(built-in sample)") : p->script_path())
        .set("status", p->status())
        .set("dialect", info.dialect)
        .set("width", p->width())
        .set("height", p->height())
        .set("visible", p->visible())
        .set("missing_api", std::move(missing))
        .set("files", std::move(files));
}

Panel* find_panel(const Json& args) {
    auto& live = Panel::live();
    if (live.empty()) throw mcp::ToolError("No JS Panel is open. Add a JS Panel element to the layout (or a Panels UI skin panel) first.");
    const Json& want = args["panel"];
    if (want.is_null()) {
        if (live.size() == 1) return live[0];
        throw mcp::ToolError("Several panels are open: pass `panel` (an id or name from list_panels).");
    }
    if (want.is_number()) {
        const double id = want.as_number();
        if (id >= 0 && id < (double)live.size() && (double)(int)id == id) return live[(size_t)id];
        throw mcp::ToolError("No panel with id " + Json(id).dump() + " (see list_panels)");
    }
    const std::string key = lower(want.as_string());
    std::vector<Panel*> hits;
    for (Panel* p : live)
        if (lower(panel_name(p)) == key || lower(p->menu_label()) == key || lower(file_name(p->script_path())) == key) hits.push_back(p);
    if (hits.size() == 1) return hits[0];
    if (hits.empty()) throw mcp::ToolError("No panel named \"" + want.as_string() + "\" (see list_panels)");
    throw mcp::ToolError("Several panels match \"" + want.as_string() + "\": pass its numeric id from list_panels.");
}

std::string panel_report(Panel* p, unsigned long long& seen) {
    std::string out = "status: " + p->status() + "\n";
    if (const std::string e = p->error(); !e.empty()) out += "error:\n" + e + "\n";
    const auto lines = p->console_since(seen);
    if (!lines.empty()) {
        out += "console:\n";
        for (const auto& l : lines) out += l + "\n";
    }
    return out;
}

std::string api_guide() {
    const std::string readme(bundled_js("readme"));
    const std::size_t start = readme.find("## What's implemented");
    if (start == std::string::npos) return readme;
    const std::size_t end = readme.find("\n## ", start + 4);
    return readme.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

const std::string& cached_typings() {
    static const std::string t = api_typings();
    return t;
}

void backup_once(Panel* p) {
    const std::string& path = p->script_path();
    std::string old;
    if (path.empty() || !p->read_text_file(path, old)) return;
    const std::string dir = profile_dir() + "foo_js_panel" + kPathSep + "backups" + kPathSep;
    char hash[20];
    std::snprintf(hash, sizeof hash, "%016llx", fnv1a(path));
    const std::string target = dir + file_name(path) + "." + hash + ".orig";
    std::error_code ec;
    if (std::filesystem::exists(fs_path(target), ec)) return;
    std::filesystem::create_directories(fs_path(dir), ec);
    if (write_file(target, old)) log::info("mcp", "kept the original of " + path + " as " + target);
}

const Json kPanelArg = Json::object()
                           .set("type", Json::array().push("integer").push("string"))
                           .set("description", "Panel id or name from list_panels; may be left out when only one panel is open.");

bool same_file(const std::string& a, const std::string& b) {
    std::error_code ec;
    return std::filesystem::equivalent(fs_path(a), fs_path(b), ec);
}

bool is_script(const std::string& path) {
    const std::string l = lower(path);
    for (const char* ext : { ".js", ".mjs" })
        if (l.size() > std::strlen(ext) && l.compare(l.size() - std::strlen(ext), std::string::npos, ext) == 0) return true;
    return false;
}

mcp::FilePolicy file_policy() {
    mcp::FilePolicy p;
    p.roots = [] {
        std::vector<std::string> roots{ profile_dir() };
        if (const std::string web = mcp_web::template_dir(); !web.empty()) roots.push_back(web);
        for (Panel* panel : Panel::live())
            for (const std::string& f : panel->source_files()) {
                const std::string dir = script_dir_of(f);
                if (!dir.empty() && std::find(roots.begin(), roots.end(), dir) == roots.end()) roots.push_back(dir);
            }
        return roots;
    };
    p.check = [](const std::string& path, const std::string& text) { return is_script(path) ? check_syntax(text, path) : std::string(); };
    p.after_write = [](const std::string& path) {
        std::string out;
        int id = 0;
        for (Panel* panel : Panel::live()) {
            const auto files = panel->source_files();
            if (std::any_of(files.begin(), files.end(), [&](const std::string& f) { return same_file(f, path); })) {
                unsigned long long seen = 0;
                panel->console_since(seen);
                panel->reload();
                out += "panel " + std::to_string(id) + " (" + panel_name(panel) + ") reloaded\n" + panel_report(panel, seen);
            }
            ++id;
        }
        out += mcp_web::after_write(path);
        return out.empty() ? std::string("no open panel or Web UI window uses this file\n") : out;
    };
    p.backupDir = profile_dir() + "foo_js_panel" + kPathSep + "backups";
    p.where = "the foobar2000 profile folder";
    return p;
}

std::vector<mcp::Tool> tools() {
    using mcp::prop;
    using mcp::schema;
    std::vector<mcp::Tool> t;
    t.push_back({ "list_panels", "Lists the open JS Panels: id, name, script file, status (running or the error), dialect, size and the API names the script used that JS Panel lacks.",
                  schema({}), [](const Json&) {
                      Json out = Json::array();
                      int id = 0;
                      for (Panel* p : Panel::live()) out.push(describe(p, id++));
                      return text(out.dump());
                  } });
    t.push_back({ "get_api_reference",
                  "JS Panel's API. topic 'guide': every object, callback and member with its arguments and behaviour (the README's reference). topic 'typings': a TypeScript declaration of every name the engine has. topic 'web': the Web UI (templates, window.fb2k / window.gf) and every method it answers. Without a topic, guide and typings.",
                  schema({ { "topic", Json::object().set("type", "string").set("enum", Json::array().push("guide").push("typings").push("web")) } }),
                  [](const Json& args) {
                      const std::string& topic = args["topic"].as_string();
                      if (topic == "guide") return text(api_guide());
                      if (topic == "typings") return text(cached_typings());
                      if (topic == "web") return text(mcp_web::reference());
                      return text(api_guide() + "\n\n" + cached_typings());
                  } });
    t.push_back({ "get_samples", "The built-in sample scripts. Without `name`, lists them; with a name (or file name) returns that sample's source.",
                  schema({ { "name", prop("string", "Sample name or file name") } }), [](const Json& args) {
                      const std::string want = lower(args["name"].as_string());
                      std::string list;
                      for (const Sample& s : samples()) {
                          if (!want.empty() && (lower(s.name) == want || lower(s.file) == want)) return text(sample_text(s));
                          list += std::string(s.name) + " (" + s.file + ")\n";
                      }
                      if (!want.empty()) throw mcp::ToolError("No sample named \"" + args["name"].as_string() + "\". Samples:\n" + list);
                      return text(list);
                  } });
    t.push_back({ "check_script", "Compiles a script without running it and returns the syntax error, if any.",
                  schema({ { "code", prop("string", "The script source") } }, { "code" }), [](const Json& args) {
                      const std::string err = check_syntax(mcp::arg_string(args, "code"), "script.js");
                      return err.empty() ? text("OK") : mcp::Result{ { mcp::Content::of_text(err) }, true };
                  } });
    t.push_back({ "get_panel_script", "Returns a panel's script file path and source.", schema({ { "panel", kPanelArg } }), [](const Json& args) {
                      Panel* p = find_panel(args);
                      return text("// file: " + (p->script_path().empty() ? std::string("(built-in sample)") : p->script_path()) + "\n" + p->current_source());
                  } });
    t.push_back({ "set_panel_script",
                  "Replaces a panel's script: checks the syntax, writes the panel's script file (a panel on the built-in sample gets a new file in <profile>/foo_js_panel), reloads the panel and returns its status, error and console output. Other panels running the same file reload too.",
                  schema({ { "panel", kPanelArg }, { "code", prop("string", "The complete new script source") } }, { "code" }), [](const Json& args) {
                      Panel* p = find_panel(args);
                      const std::string& code = mcp::arg_string(args, "code");
                      if (const std::string err = check_syntax(code, p->script_path().empty() ? "script.js" : p->script_path()); !err.empty())
                          return mcp::Result{ { mcp::Content::of_text("Not applied, syntax error: " + err) }, true };
                      backup_once(p);
                      unsigned long long seen = 0;
                      p->console_since(seen);
                      const std::string applied = p->apply_source(code);
                      return mcp::Result{ { mcp::Content::of_text(applied + "\nfile: " + p->script_path() + "\n" + panel_report(p, seen)) },
                                          !p->error().empty() || applied.rfind("Applied", 0) != 0 };
                  } });
    t.push_back({ "reload_panel", "Reloads a panel's script from its file and returns its status and console output.", schema({ { "panel", kPanelArg } }),
                  [](const Json& args) {
                      Panel* p = find_panel(args);
                      unsigned long long seen = 0;
                      p->console_since(seen);
                      p->reload();
                      return text(panel_report(p, seen));
                  } });
    t.push_back({ "evaluate",
                  "Runs JavaScript in a panel's global scope (like the script editor's console) and returns the result, inspected. Use it to read the script's state or call the API (fb, plman, utils, window...).",
                  schema({ { "panel", kPanelArg }, { "code", prop("string", "Expression or statements") } }, { "code" }),
                  [](const Json& args) { return text(find_panel(args)->evaluate(mcp::arg_string(args, "code"))); } });
    t.push_back({ "get_console",
                  "A panel's status, full error with stack, and console.log output (the last 200 lines; pass `since` from a previous call's next_since for only the new ones).",
                  schema({ { "panel", kPanelArg }, { "since", prop("integer", "next_since from a previous call") } }), [](const Json& args) {
                      Panel* p = find_panel(args);
                      unsigned long long seen = (unsigned long long)std::max(0.0, args["since"].as_number());
                      std::string out = panel_report(p, seen);
                      return text(out + "next_since: " + std::to_string(seen));
                  } });
    t.push_back({ "screenshot_panel", "Paints a panel (its on_paint) into a PNG at its current size and returns the image.", schema({ { "panel", kPanelArg } }),
                  [](const Json& args) {
                      Panel* p = find_panel(args);
                      pui::gfx::Pixels px;
                      if (!p->snapshot(px)) throw mcp::ToolError("The panel has no size or no running script (status: " + p->status() + ")");
                      const std::string png = mcp::png(px.pargb.data(), px.w, px.h);
                      if (png.empty()) throw mcp::ToolError("Couldn't encode the image");
                      return mcp::Result{ { mcp::Content::of_image(png), mcp::Content::of_text(std::to_string(px.w) + "x" + std::to_string(px.h) + ", status: " + p->status()) }, false };
                  } });
    t.push_back({ "send_mouse",
                  "Sends the panel a mouse event at x, y (panel coordinates) as if the user did it: click, double_click, move, or wheel (step: +1 up, -1 down). Take a screenshot afterwards to see the effect.",
                  schema({ { "panel", kPanelArg },
                           { "action", Json::object().set("type", "string").set("enum", Json::array().push("click").push("double_click").push("move").push("wheel")) },
                           { "x", prop("integer", "X in the panel") },
                           { "y", prop("integer", "Y in the panel") },
                           { "step", prop("integer", "Wheel notches, positive is up") } },
                         { "action", "x", "y" }),
                  [](const Json& args) {
                      Panel* p = find_panel(args);
                      const std::string& action = mcp::arg_string(args, "action");
                      const int x = (int)args["x"].as_number(), y = (int)args["y"].as_number();
                      unsigned long long seen = 0;
                      p->console_since(seen);
                      p->mouse(Mouse::Move, x, y, 0);
                      if (action == "click" || action == "double_click") {
                          p->mouse(Mouse::LeftDown, x, y, 1);
                          p->mouse(Mouse::LeftUp, x, y, 0);
                          if (action == "double_click") {
                              p->mouse(Mouse::LeftDouble, x, y, 1);
                              p->mouse(Mouse::LeftUp, x, y, 0);
                          }
                      } else if (action == "wheel") p->wheel(args["step"].is_number() ? (int)args["step"].as_number() : 1);
                      else if (action != "move") throw mcp::ToolError("action must be click, double_click, move or wheel");
                      return text(panel_report(p, seen));
                  } });
    t.push_back({ "read_log", "The last lines of foo_js_panel.log (warnings and errors; info lines too when View > JS Panel > Verbose logging is on).",
                  schema({ { "lines", prop("integer", "How many lines, 100 by default") } }), [](const Json& args) {
                      const auto all = log::Logger::get().recent();
                      const size_t n = (size_t)std::max(1.0, args["lines"].as_number(100));
                      std::string out = "log: " + log::Logger::get().path() + "\n";
                      for (size_t i = all.size() > n ? all.size() - n : 0; i < all.size(); ++i) out += all[i] + "\n";
                      return text(out);
                  } });
    t.push_back({ "get_diagnostics", "The Copy Diagnostics report: versions, OS, components, every panel's status, memory, slowest callbacks and missing API, and the recent log.",
                  schema({}), [](const Json&) { return text(collect_diagnostics()); } });
    for (mcp::Tool& tool : mcp::file_tools(file_policy())) t.push_back(std::move(tool));
    for (mcp::Tool& tool : mcp_web::tools()) t.push_back(std::move(tool));
    auto trace = [](const std::string& line) { log::info("mcp", line); };
    t = mcp::on_thread(std::move(t), [](std::function<void()> fn) { fb2k::inMainThread(std::move(fn)); }, g_quitting, trace);
    for (mcp::Tool& tool : mcp_web::async_tools(g_quitting, trace)) t.push_back(std::move(tool));
    return t;
}

std::string token() {
    if (cfg_mcp_token.get().is_empty()) cfg_mcp_token = mcp::random_token().c_str();
    return cfg_mcp_token.get().c_str();
}

void stop() {
    if (!listener().running()) return;
    listener().stop();
    log::note("mcp", "server stopped");
}

void start() {
    stop();
    auto server = std::make_shared<const mcp::Server>(mcp::ServerInfo{ "foo_js_panel", JSP_VERSION, kInstructions, token() }, tools());
    std::string error;
    const bool ok = listener().start(kFirstPort, kPortTries,
                                     [server](const mcp::HttpRequest& req) {
                                         mcp::HttpResponse r = server->handle(req);
                                         if ((r.status == 401 || r.status == 403) && ++g_rejected <= 20)
                                             log::warn("mcp", "refused a request (" + std::to_string(r.status) + ": " + r.body.substr(0, r.body.find('\n')) + "; Host " +
                                                                  (req.headers.count("host") ? req.headers.at("host") : std::string("none")) + ")");
                                         return r;
                                     },
                                     error);
    if (ok) log::note("mcp", "server listening on http://127.0.0.1:" + std::to_string(listener().port()) + "/mcp");
    else log::warn("mcp", "server didn't start: " + error);
}

class McpInit : public initquit {
public:
    void on_init() override {
        if (cfg_mcp.get()) start();
    }
    void on_quit() override {
        g_quitting = true;
        stop();
    }
};
FB2K_SERVICE_FACTORY(McpInit);

}

bool mcp_enabled() { return cfg_mcp.get(); }

void set_mcp_enabled(bool on) {
    cfg_mcp = on;
    if (on) start();
    else stop();
}

void mcp_new_token() {
    cfg_mcp_token = mcp::random_token().c_str();
    if (cfg_mcp.get()) start();
}

std::string mcp_status() {
    if (!cfg_mcp.get()) return "off";
    if (!listener().running()) return "on, not listening (see the log)";
    return "listening on http://127.0.0.1:" + std::to_string(listener().port()) + "/mcp";
}

std::string mcp_setup_text() {
    return mcp::setup_text("foo_js_panel", "http://127.0.0.1:" + std::to_string(listener().port()) + "/mcp", token());
}

}
