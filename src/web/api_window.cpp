#include "web/host.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace jsp::web {

namespace {

WebWindow* caller(const Call& c) {
    WebWindow* w = find_window(c.window());
    if (!w) fail("NO_WINDOW", "there is no window");
    return w;
}

WebWindow* target(const Call& c) {
    const std::string id = c.str("windowId");
    if (id.empty()) return caller(c);
    WebWindow* w = find_window(id);
    if (!w) fail("NOT_FOUND", "no window " + id);
    return w;
}

std::vector<Rect> rects(const Json& list) {
    std::vector<Rect> out;
    for (const Json& r : list.items())
        if (r.is_object()) out.push_back({ r["x"].as_number(), r["y"].as_number(), r["width"].as_number(), r["height"].as_number() });
    return out;
}

Json bounds_json(const Rect& b) { return Json::object().set("x", b.x).set("y", b.y).set("width", b.w).set("height", b.h); }

Json state_json(WebWindow* w) {
    const WindowState s = w->state();
    return bounds_json(s.bounds)
        .set("windowId", w->id)
        .set("maximized", s.maximized)
        .set("isMaximized", s.maximized)
        .set("minimized", s.minimized)
        .set("isMinimized", s.minimized)
        .set("fullscreen", s.fullscreen)
        .set("isFullscreen", s.fullscreen)
        .set("alwaysOnTop", s.topmost)
        .set("isAlwaysOnTop", s.topmost)
        .set("focused", s.focused)
        .set("isFocused", s.focused)
        .set("active", s.focused)
        .set("isActive", s.focused);
}

int g_popupSeq = 0;

}

void emit_gf_window_state(WebWindow* w);

void emit_window_state(WebWindow* w) {
    if (subscribed("window:stateChanged")) emit("window:stateChanged", state_json(w));
    emit_gf_window_state(w);
}

JSP_WEB_API(register_window) {
    def("window.getMode", [](const Call& c) {
        WebWindow* w = find_window(c.window());
        const bool panel = w && w->panel;
        return Json::object().set("mode", panel ? "panel" : "standalone").set("panelMode", panel).set("windowId", c.window());
    });
    def("window.setFrameless", [](const Call& c) {
        WebWindow* w = caller(c);
        w->set_frameless(c.flag("frameless", true));
        return Json::object().set("frameless", w->frameless);
    });
    def("window.getState", [](const Call& c) {
        WebWindow* w = find_window(c.window());
        if (!w)
            return Json::object().set("maximized", false).set("minimized", false).set("fullscreen", false).set("alwaysOnTop", false).set("focused", false).set("width", 0).set("height", 0).set("x", 0).set("y", 0);
        return state_json(w);
    });
    def("window.setMinSize", [](const Call& c) {
        const Rect r = caller(c)->set_min_size(std::floor(c.number("width")), std::floor(c.number("height")));
        return Json::object().set("width", r.w).set("height", r.h);
    });
    def("window.getBounds", [](const Call& c) {
        WebWindow* w = find_window(c.window());
        return w ? bounds_json(w->state().bounds) : bounds_json({});
    });
    def("window.setBounds", [](const Call& c) {
        WebWindow* w = caller(c);
        Rect b = w->state().bounds;
        if (c.has("x")) b.x = std::floor(c.number("x"));
        if (c.has("y")) b.y = std::floor(c.number("y"));
        if (c.has("width")) b.w = std::floor(c.number("width"));
        if (c.has("height")) b.h = std::floor(c.number("height"));
        w->set_bounds(b);
        return Json();
    });
    def("window.setDragRegions", [](const Call& c) {
        auto r = rects(c.array("regions"));
        const size_t n = r.size();
        caller(c)->set_drag_regions(std::move(r), false);
        return Json::object().set("count", num(n));
    });
    def("window.setNoDragRegions", [](const Call& c) {
        auto r = rects(c.array("regions"));
        const size_t n = r.size();
        caller(c)->set_drag_regions(std::move(r), true);
        return Json::object().set("count", num(n));
    });
    def("window.setMaximizeButtonRegion", [](const Call&) { return Json::object().set("snapLayouts", false); });
    def("window.setBackgroundTransparency", [](const Call&) -> Json { fail("NOT_SUPPORTED", "backdrop materials are not available"); });
    def("window.setMica", [](const Call&) -> Json { fail("NOT_SUPPORTED", "Mica is not available"); });
    def("window.minimize", [](const Call& c) {
        caller(c)->minimize();
        return Json();
    });
    def("window.maximize", [](const Call& c) {
        caller(c)->maximize();
        return Json();
    });
    def("window.restore", [](const Call& c) {
        caller(c)->restore();
        return Json();
    });
    def("window.close", [](const Call& c) {
        if (WebWindow* w = find_window(c.window())) post([id = w->id] {
                if (WebWindow* x = find_window(id)) x->close();
            });
        return Json();
    });
    def("window.setTitle", [](const Call& c) {
        caller(c)->set_title(c.str("title"));
        return Json();
    });
    def("window.startDrag", [](const Call& c) {
        caller(c)->start_drag();
        return Json();
    });
    def("window.createPopup", [](const Call& c) {
        int popups = 0;
        for (WebWindow* w : windows()) popups += !w->main && !w->panel;
        if (popups >= 8) fail("OPERATION_FAILED", "8 popups are already open");
        WebWindow* w = open_popup(c, "popup-" + std::to_string(++g_popupSeq));
        if (!w) fail("OPERATION_FAILED", "the window cannot be created");
        emit("window:popupOpened", Json::object().set("windowId", w->id));
        return Json::object().set("windowId", w->id);
    });
    def("window.getAllWindows", [](const Call&) {
        Json items = Json::array();
        for (WebWindow* w : windows()) {
            Json d = Json::object()
                         .set("windowId", w->id)
                         .set("isMain", w->main)
                         .set("title", w->title())
                         .set("bounds", bounds_json(w->state().bounds))
                         .set("backdropPolicy", Json::object())
                         .set("resolvedBackdropPolicy", Json::object())
                         .set("capabilities", Json::object())
                         .set("shell", Json::object());
            if (!w->main) d.set("url", w->url).set("profile", w->profile);
            items.push(d);
        }
        return Json::object().set("items", items);
    });
    def("window.focus", [](const Call& c) {
        target(c)->focus();
        return Json();
    });
    def("window.setFullscreen", [](const Call& c) {
        const bool on = c.flag("enabled");
        caller(c)->set_fullscreen(on);
        return Json::object().set("fullscreen", on);
    });
    def("window.closePopup", [](const Call& c) {
        const std::string id = c.required("windowId");
        WebWindow* w = find_window(id);
        if (!w) fail("NOT_FOUND", "no popup " + id);
        if (w->main || w->panel) fail("INVALID_PARAMS", id + " is not a popup");
        post([id] {
            if (WebWindow* x = find_window(id)) x->close();
        });
        return Json();
    });
    def("window.setAlwaysOnTop", [](const Call& c) {
        WebWindow* w = caller(c);
        const bool on = c.flag("enabled");
        w->set_always_on_top(on);
        emit("window:alwaysOnTopChanged", Json::object().set("windowId", w->id).set("alwaysOnTop", on));
        return Json();
    });
}


namespace {

Json gf_win(WebWindow* w) {
    const WindowState s = w->state();
    return Json::object()
        .set("name", w->id)
        .set("focused", s.focused)
        .set("minimized", s.minimized)
        .set("maximized", s.maximized)
        .set("fullscreen", s.fullscreen)
        .set("topmost", s.topmost)
        .set("zoom", w->zoom())
        .set("customFrame", w->frameless)
        .set("x", s.bounds.x)
        .set("y", s.bounds.y)
        .set("width", s.bounds.w)
        .set("height", s.bounds.h);
}

WebWindow* gf_target(const Call& c) {
    WebWindow* w = find_window(c.str("name").empty() ? c.window() : c.str("name"));
    if (!w) fail("NOT_FOUND", "no such window");
    return w;
}

}

void emit_gf_window_state(WebWindow* w) {
    if (subscribed("window.state")) emit_to(w->id, "window.state", Json::object().set("state", gf_win(w)));
}

JSP_WEB_API(register_gf_window) {
    def("__window.drag", [](const Call& c) {
        WebWindow* w = gf_target(c);
        if (c.flag("double")) w->titlebar_double_click();
        else w->start_drag();
        return Json();
    });
    def("__window.chrome", [](const Call& c) {
        gf_target(c)->set_chrome_band(std::max(0.0, c.number("height")));
        return Json();
    });
    def("gf/window.getState", [](const Call& c) { return gf_win(gf_target(c)); });
    def("gf/window.getBounds", [](const Call& c) {
        const Rect b = gf_target(c)->state().bounds;
        return Json::object().set("x", b.x).set("y", b.y).set("width", b.w).set("height", b.h);
    });
    def("gf/window.setBounds", [](const Call& c) {
        gf_target(c)->set_bounds({ c.number("x"), c.number("y"), c.number("width"), c.number("height") });
        return Json();
    });
    def("gf/window.setMinSize", [](const Call& c) {
        gf_target(c)->set_min_size(c.number("width"), c.number("height"));
        return Json();
    });
    def("gf/window.setTitle", [](const Call& c) {
        gf_target(c)->set_title(c.str("title"));
        return Json();
    });
    def("gf/window.setZoom", [](const Call& c) { return Json::object().set("zoom", gf_target(c)->set_zoom(std::clamp(c.number("zoom", 1), 0.25, 5.0))); });
    def("gf/window.setFullscreen", [](const Call& c) {
        WebWindow* w = gf_target(c);
        w->set_fullscreen(c.flag("on"));
        return gf_win(w);
    });
    def("gf/window.minimize", [](const Call& c) {
        gf_target(c)->minimize();
        return Json();
    });
    def("gf/window.toggleMaximize", [](const Call& c) {
        WebWindow* w = gf_target(c);
        if (w->state().maximized) w->restore();
        else w->maximize();
        return gf_win(w);
    });
    def("gf/window.focus", [](const Call& c) {
        gf_target(c)->focus();
        return Json();
    });
    def("gf/window.setTopmost", [](const Call& c) {
        gf_target(c)->set_always_on_top(c.flag("on"));
        return Json();
    });
    def("gf/window.setFrame", [](const Call& c) {
        WebWindow* w = gf_target(c);
        w->set_frameless(c.flag("custom") && w->supports_css_drag());
        return Json::object().set("customFrame", w->frameless);
    });
    def("gf/window.setMaximizeButton", [](const Call&) { return Json(); });
    def("gf/window.setBackdrop", [](const Call& c) {
        const std::string kind = c.str("kind", "none");
        if (kind != "none" && kind != "mica" && kind != "mica-alt" && kind != "acrylic") fail("INVALID_PARAMS", "unknown backdrop " + kind);
        return Json::object().set("applied", gf_target(c)->set_backdrop(kind, c.flag("dark", true)));
    });
    def("gf/window.setBackground", [](const Call& c) {
        gf_target(c)->set_background(c.str("color"));
        return Json();
    });
    def("gf/window.open", [](const Call& c) {
        const std::string name = c.required("name");
        if (WebWindow* w = find_window(name)) {
            w->focus();
            return Json::object().set("name", name).set("opened", false);
        }
        WebWindow* main = find_window("main");
        const double k = main ? main->scale() : 1.0;
        Json p = Json::object()
                     .set("url", c.str("page"))
                     .set("title", "foobar2000")
                     .set("width", c.number("width", 400) * k)
                     .set("height", c.number("height", 120) * k)
                     .set("frame", !c.flag("customFrame"))
                     .set("alwaysOnTop", c.flag("topmost"))
                     .set("resizable", c.flag("resizable", true));
        if (c.has("x") && c.has("y")) p.set("x", c.number("x")).set("y", c.number("y"));
        WebWindow* w = open_popup(Call(c.window(), p), name);
        if (!w) fail("OPERATION_FAILED", "the window cannot be created");
        return Json::object().set("name", w->id).set("opened", true);
    });
    def("gf/window.list", [](const Call&) {
        Json list = Json::array();
        for (WebWindow* w : windows()) {
            const WindowState s = w->state();
            list.push(Json::object().set("name", w->id).set("page", w->main ? std::string("index.html") : w->url).set("focused", s.focused).set("minimized", s.minimized));
        }
        return Json::object().set("windows", list);
    });
    def("gf/window.close", [](const Call& c) {
        const std::string name = c.str("name").empty() ? c.window() : c.str("name");
        WebWindow* w = find_window(name);
        if (!w) return Json::object().set("closed", false);
        post([name] {
            if (WebWindow* x = find_window(name)) x->close();
        });
        return Json::object().set("closed", true);
    });
}

}
