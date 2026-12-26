#include "web/host.h"

#include <algorithm>

namespace jsp::web {

namespace {

TrayState g_tray;
std::vector<TaskbarButton> g_buttons;
bool g_progress = false;

constexpr std::size_t kMaxTrayItems = 40, kMaxButtons = 7;

std::string clip(const std::string& s, std::size_t n) { return s.size() > n ? s.substr(0, n) : s; }

void fire(const char* event, const Json& payload) {
    if (subscribed(event)) emit(event, payload);
}

TrayItem tray_item(const Json& j) {
    TrayItem it;
    const std::string type = j["type"].is_string() ? j["type"].as_string() : "";
    it.separator = type == "separator";
    it.title = type == "title";
    if (j["id"].is_string()) it.id = clip(j["id"].as_string(), 32);
    if (j["label"].is_string()) it.label = clip(j["label"].as_string(), 200);
    if (j["action"].is_string()) it.action = j["action"].as_string();
    it.checked = j["checked"].as_bool(false);
    it.enabled = j["enabled"].as_bool(true);
    return it;
}

TaskbarButton button(const Json& j) {
    TaskbarButton b;
    b.id = j["id"].is_string() ? clip(j["id"].as_string(), 32) : "";
    if (j["icon"].is_string()) b.icon = base64_decode(j["icon"].as_string());
    if (j["tooltip"].is_string()) b.tooltip = clip(j["tooltip"].as_string(), 259);
    b.enabled = j["enabled"].as_bool(true);
    b.visible = j["visible"].as_bool(true);
    return b;
}

void run_action(const std::string& action) {
    auto pc = playback_control::get();
    if (action == "play-pause") pc->play_or_pause();
    else if (action == "previous") pc->start(playback_control::track_command_prev);
    else if (action == "next") pc->start(playback_control::track_command_next);
    else if (action == "stop") pc->stop();
    else if (action == "show") show_main_window();
    else if (action == "exit") post([] { standard_commands::main_exit(); });
}

}

const TrayState& tray_state() { return g_tray; }

void tray_clicked(bool twice) {
    show_main_window();
    fire("tray.clicked", Json::object().set("button", twice ? "double" : "left"));
}

void tray_chosen(const std::string& id) {
    auto it = std::find_if(g_tray.items.begin(), g_tray.items.end(), [&](const TrayItem& i) { return i.id == id && !i.separator && !i.title; });
    if (it == g_tray.items.end()) return;
    const std::string action = it->action;
    fire("tray.menuItem", Json::object().set("id", id));
    run_action(action);
}

void tray_stop() {
    if (g_progress) taskbar_progress("none", 0);
    g_progress = false;
    if (!g_tray.shown && g_buttons.empty()) return;
    g_tray = TrayState{};
    g_buttons.clear();
    tray_update();
}

void taskbar_clicked(const std::string& id) { fire("taskbar.buttonClicked", Json::object().set("id", id)); }

JSP_WEB_API(register_shell) {
    def("gf/tray.show", [](const Call& c) {
        g_tray.player = c.flag("player");
        g_tray.icon = g_tray.player ? std::string() : base64_decode(c.str("icon"));
        if (!g_tray.player && g_tray.icon.empty()) fail("INVALID_PARAMS", "icon must be a base64 .ico or player must be true");
        g_tray.tooltip = clip(c.str("tooltip"), 127);
        g_tray.shown = true;
        tray_update();
        return Json::object().set("shown", true);
    });
    def("gf/tray.hide", [](const Call&) {
        g_tray.shown = false;
        g_tray.hideOnMinimize = g_tray.hideOnClose = false;
        tray_update();
        show_main_window();
        return Json();
    });
    def("gf/tray.setTooltip", [](const Call& c) {
        g_tray.tooltip = clip(c.str("tooltip"), 127);
        tray_update();
        return Json();
    });
    def("gf/tray.setMenu", [](const Call& c) {
        g_tray.items.clear();
        for (const Json& j : c.array("items").items())
            if (j.is_object() && g_tray.items.size() < kMaxTrayItems) g_tray.items.push_back(tray_item(j));
        tray_update();
        return Json::object().set("count", num(g_tray.items.size()));
    });
    def("gf/tray.updateItem", [](const Call& c) {
        const std::string id = c.required("id");
        for (TrayItem& it : g_tray.items)
            if (it.id == id) {
                if (c.has("checked")) it.checked = c.flag("checked");
                if (c.has("enabled")) it.enabled = c.flag("enabled");
                if (c.has("label")) it.label = clip(c.str("label"), 200);
            }
        tray_update();
        return Json();
    });
    def("gf/tray.setHide", [](const Call& c) {
        g_tray.hideOnMinimize = g_tray.shown && c.flag("minimize");
        g_tray.hideOnClose = g_tray.shown && c.flag("close");
        return Json::object().set("minimize", g_tray.hideOnMinimize).set("close", g_tray.hideOnClose);
    });
    def("gf/taskbar.setButtons", [](const Call& c) {
        std::vector<TaskbarButton> list;
        for (const Json& j : c.array("buttons").items())
            if (j.is_object() && list.size() < kMaxButtons) list.push_back(button(j));
        if (!taskbar_buttons(list)) fail("UNSUPPORTED", "thumbnail buttons are a Windows taskbar feature");
        g_buttons = list;
        return Json::object().set("count", num(list.size()));
    });
    def("gf/taskbar.updateButton", [](const Call& c) {
        const std::string id = c.required("id");
        auto it = std::find_if(g_buttons.begin(), g_buttons.end(), [&](const TaskbarButton& b) { return b.id == id; });
        if (it == g_buttons.end()) fail("NOT_FOUND", "no button " + id);
        if (c.has("icon")) it->icon = base64_decode(c.str("icon"));
        if (c.has("tooltip")) it->tooltip = clip(c.str("tooltip"), 259);
        if (c.has("enabled")) it->enabled = c.flag("enabled");
        if (c.has("visible")) it->visible = c.flag("visible");
        if (!taskbar_buttons(g_buttons)) fail("UNSUPPORTED", "thumbnail buttons are a Windows taskbar feature");
        return Json();
    });
    def("gf/taskbar.setProgress", [](const Call& c) {
        static const char* states[] = { "none", "normal", "paused", "error", "indeterminate" };
        const std::string state = c.str("state", "none");
        if (std::none_of(std::begin(states), std::end(states), [&](const char* s) { return state == s; })) fail("INVALID_PARAMS", "unknown state " + state);
        if (!taskbar_progress(state, std::clamp(c.number("value"), 0.0, 1.0))) fail("UNSUPPORTED", "taskbar progress is not available");
        g_progress = state != "none";
        return Json();
    });
}

}
