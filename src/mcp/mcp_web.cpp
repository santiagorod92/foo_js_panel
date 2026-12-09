#include "../fb2k.h"
#include "mcp_web.h"
#include "../core/bundled_js.h"
#include "../core/fs_util.h"
#include "../web/host.h"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>

namespace jsp::mcp_web {

namespace {

namespace mcp = pui::mcp;
using pui::mcp::Json;
using web::WebWindow;

constexpr std::size_t kMaxText = 100000;

mcp::Result text(std::string s) { return { { mcp::Content::of_text(std::move(s)) }, false }; }
mcp::Result failure(std::string s) { return { { mcp::Content::of_text(std::move(s)) }, true }; }

std::string clip(std::string s) {
    if (s.size() > kMaxText) s = s.substr(0, kMaxText) + "\n… (cut at " + std::to_string(kMaxText) + " bytes)";
    return s;
}

const Json kWindowArg = Json::object().set("type", "string").set("description", "Window id from list_web_windows; the main window when left out.");

WebWindow* find_window(const Json& args) {
    if (!web::active())
        throw mcp::ToolError("The Web UI isn't running: choose Web UI (JS Panel) in Preferences > Display and restart foobar2000. The tools for panels (list_panels…) work in the other user interfaces.");
    const std::string id = args["window"].is_string() && !args["window"].as_string().empty() ? args["window"].as_string() : std::string("main");
    if (WebWindow* w = web::find_window(id)) return w;
    throw mcp::ToolError("No Web UI window \"" + id + "\" (see list_web_windows)");
}

Json describe(WebWindow* w) {
    const web::WindowState s = w->state();
    return Json::object()
        .set("window", w->id)
        .set("main", w->main)
        .set("page", w->main ? std::string("index.html") : w->url)
        .set("title", w->title())
        .set("width", s.bounds.w)
        .set("height", s.bounds.h)
        .set("zoom", w->zoom())
        .set("custom_frame", w->frameless)
        .set("maximized", s.maximized)
        .set("minimized", s.minimized)
        .set("fullscreen", s.fullscreen)
        .set("focused", s.focused);
}

std::string section(const std::string& doc, const std::string& heading) {
    const std::size_t start = doc.find(heading);
    if (start == std::string::npos) return {};
    const std::size_t end = doc.find("\n## ", start + 4);
    return doc.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

bool is_under(const std::string& path, const std::string& root) {
    if (root.empty()) return false;
    std::error_code ec;
    const auto rel = std::filesystem::relative(fs_path(path), fs_path(root), ec);
    return !ec && !rel.empty() && *rel.begin() != std::filesystem::path("..");
}

using Finish = std::function<void(mcp::Result)>;
using Start = std::function<void(const Json&, Finish)>;

mcp::Tool waiting(std::string name, std::string description, Json schema, Start start, const std::atomic<bool>& quitting, std::function<void(const std::string&)> trace) {
    mcp::Tool t{ name, std::move(description), std::move(schema), nullptr };
    t.run = [name, start = std::move(start), &quitting, trace](const Json& args) {
        if (trace) trace("tool " + name);
        struct State {
            std::mutex mu;
            std::condition_variable cv;
            bool done = false;
            mcp::Result result;
        };
        auto st = std::make_shared<State>();
        Finish finish = [st](mcp::Result r) {
            std::lock_guard<std::mutex> lock(st->mu);
            if (st->done) return;
            st->result = std::move(r);
            st->done = true;
            st->cv.notify_all();
        };
        fb2k::inMainThread([start, args, finish] {
            try {
                start(args, finish);
            } catch (const mcp::ToolError& e) {
                finish(failure(e.what()));
            } catch (const std::exception& e) {
                finish(failure(std::string("failed: ") + e.what()));
            }
        });
        std::unique_lock<std::mutex> lock(st->mu);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!st->done) {
            if (quitting) throw mcp::ToolError("foobar2000 is closing");
            if (std::chrono::steady_clock::now() > deadline)
                throw mcp::ToolError("No answer in 30 s (the page may be busy, still loading, or not running the Web UI's bridge)");
            st->cv.wait_for(lock, std::chrono::milliseconds(100));
        }
        return std::move(st->result);
    };
    return t;
}

}

std::string template_dir() { return web::template_root(); }

std::string after_write(const std::string& path) {
    if (!web::active() || !is_under(path, web::template_root())) return {};
    std::string out;
    for (WebWindow* w : web::windows()) {
        w->reload();
        out += "web window " + w->id + " reloaded\n";
    }
    return out;
}

std::string reference() {
    web::register_all();
    std::string out = section(std::string(bundled_js("readme")), "## Web UI");
    out += "\n\n## Web UI methods\n\nwindow.fb2k.invoke(name, params) (foo_ui_webview2 templates) and window.gf.call(name, params) for the gf/ ones (Gatefold 2.x templates):\n";
    for (const std::string& m : web::method_names())
        if (m.rfind("__", 0) != 0) out += m + "\n";
    return out;
}

std::vector<mcp::Tool> tools() {
    using mcp::prop;
    using mcp::schema;
    std::vector<mcp::Tool> t;
    t.push_back({ "list_web_windows",
                  "The Web UI's windows (the main one and popups such as Gatefold's mini player): id, page, title, size, zoom and state, with the template folder and which API it gets (window.fb2k or window.gf).",
                  schema({}), [](const Json&) {
                      if (!web::active()) return text("The Web UI isn't the user interface now (Preferences > Display > Web UI (JS Panel)). Template folder: " +
                                                       (web::template_root().empty() ? std::string("none") : web::template_root()));
                      Json list = Json::array();
                      for (WebWindow* w : web::windows()) list.push(describe(w));
                      return text(Json::object()
                                      .set("template", web::template_root())
                                      .set("api", web::template_wants_gf() ? "window.gf" : "window.fb2k")
                                      .set("platform", web::platform_name())
                                      .set("windows", list)
                                      .dump());
                  } });
    t.push_back({ "web_console",
                  "The Web UI pages' console.log/warn/error lines, uncaught errors and calls to methods the Web UI lacks (the last 500; pass `since` from a previous call's next_since for only the new ones, `window` to keep one window's).",
                  schema({ { "window", kWindowArg }, { "since", prop("integer", "next_since from a previous call") } }), [](const Json& args) {
                      unsigned long long seen = (unsigned long long)std::max(0.0, args["since"].as_number());
                      const std::string only = args["window"].is_string() ? args["window"].as_string() : std::string();
                      std::string out;
                      for (const web::ConsoleLine& l : web::console_since(seen))
                          if (only.empty() || l.window == only) out += "[" + l.window + "] " + (l.level == "log" ? std::string() : l.level + ": ") + l.text + "\n";
                      return text(clip(out) + "next_since: " + std::to_string(seen));
                  } });
    t.push_back({ "web_reload", "Reloads a Web UI window's page from the template (after editing its files by hand; edit_file and write_file on the template reload it already).",
                  schema({ { "window", kWindowArg } }), [](const Json& args) {
                      WebWindow* w = find_window(args);
                      w->reload();
                      return text("web window " + w->id + " reloaded");
                  } });
    return t;
}

std::vector<mcp::Tool> async_tools(const std::atomic<bool>& quitting, std::function<void(const std::string&)> trace) {
    using mcp::prop;
    using mcp::schema;
    std::vector<mcp::Tool> t;
    t.push_back(waiting(
        "web_evaluate",
        "Runs JavaScript in a Web UI page (the template's own scope: document, window.fb2k or window.gf, the theme's globals) and returns the result as JSON. An expression gives its value and may await; statements return what they `return`. Errors come back with their stack.",
        schema({ { "window", kWindowArg }, { "code", prop("string", "An expression, or statements with a return") } }, { "code" }),
        [](const Json& args, Finish finish) {
            WebWindow* w = find_window(args);
            const std::string& code = mcp::arg_string(args, "code");
            const bool expression = check_syntax("(async () => (" + code + "\n))", "web.js").empty();
            web::evaluate(w, code, expression, [finish](Json r) {
                if (r["error"].is_string()) finish(failure(clip(r["error"].as_string())));
                else finish(text(clip(r["value"].as_string())));
            });
        },
        quitting, trace));
    t.push_back(waiting(
        "web_screenshot", "Captures a Web UI window's page as a PNG at its current size and returns the image.", schema({ { "window", kWindowArg } }),
        [](const Json& args, Finish finish) {
            WebWindow* w = find_window(args);
            const std::string id = w->id;
            w->capture([finish, id](std::string png) {
                if (png.empty()) finish(failure("Couldn't capture web window " + id + " (is it still loading?)"));
                else finish({ { mcp::Content::of_image(png), mcp::Content::of_text("web window " + id) }, false });
            });
        },
        quitting, trace));
    t.push_back(waiting(
        "web_call",
        "Calls a Web UI method directly, as a page would (window.fb2k.invoke, or the gf/ names Gatefold calls through window.gf), and returns its JSON answer: playlist.getAll, playback.getState, gf/library.albums… get_api_reference topic 'web' lists them.",
        schema({ { "method", prop("string", "Method name") }, { "params", Json::object().set("type", "object").set("description", "Its parameters") }, { "window", kWindowArg } },
               { "method" }),
        [](const Json& args, Finish finish) {
            WebWindow* w = find_window(args);
            const std::string& method = mcp::arg_string(args, "method");
            if (!web::has_method(method)) throw mcp::ToolError("No Web UI method " + method + " (get_api_reference topic 'web' lists them)");
            web::dispatch(method, args["params"].is_object() ? args["params"] : Json::object(), w->id, [finish](Json r) {
                const bool failed = r.is_object() && r["success"].is_bool() && !r["success"].as_bool();
                finish({ { mcp::Content::of_text(clip(r.dump())) }, failed });
            });
        },
        quitting, trace));
    return t;
}

}
