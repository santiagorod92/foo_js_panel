#include "web/host.h"

#include <algorithm>
#include <cstdlib>

namespace jsp::web {

namespace {

std::string state_name() {
    auto pc = playback_control::get();
    if (!pc->is_playing()) return "stopped";
    return pc->is_paused() ? "paused" : "playing";
}

Json volume_json() {
    auto pc = playback_control::get();
    const float db = pc->get_volume();
    const bool muted = pc->is_muted();
    return Json::object().set("volume", muted ? 0.0 : volume_percent(db)).set("volumeDb", (double)db).set("muted", muted).set("isMuted", muted);
}

std::string order_name(t_size idx) {
    auto pm = playlist_manager::get();
    return playback_order_name(idx < pm->playback_order_get_count() ? pm->playback_order_get_name(idx) : "", idx);
}

Json order_json() {
    const t_size i = playlist_manager::get()->playback_order_get_active();
    const std::string n = order_name(i);
    return Json::object().set("order", num(i)).set("orderIndex", num(i)).set("orderName", n).set("name", n);
}

double length() {
    const double len = playback_control::get()->playback_get_length();
    return len > 0 ? len : 0;
}

Json position_json() {
    auto pc = playback_control::get();
    metadb_handle_ptr h;
    pc->get_now_playing(h);
    return Json::object()
        .set("position", pc->playback_get_position())
        .set("duration", length())
        .set("subsong", num(h.is_valid() ? h->get_subsong_index() : 0u))
        .set("path", h.is_valid() ? native_path(h->get_path()) : std::string())
        .set("hostTime", now_ms());
}

Json location_json(bool withTrack) {
    auto pm = playlist_manager::get();
    t_size pl = pfc_infinite, idx = pfc_infinite;
    if (!pm->get_playing_item_location(&pl, &idx))
        return Json::object().set("found", false).set("playlist", nullptr).set("playlistGuid", nullptr).set("index", nullptr);
    Json r = Json::object().set("found", true).set("playlist", num(pl)).set("index", num(idx)).set("playlistGuid", playlist_guid(pl));
    metadb_handle_ptr h;
    if (withTrack && pm->playlist_get_item_handle(h, pl, idx)) r.set("track", track_json(h));
    return r;
}

void emit_state() {
    if (!subscribed("playback:stateChanged")) return;
    auto pc = playback_control::get();
    emit("playback:stateChanged", Json::object()
                                      .set("state", state_name())
                                      .set("position", pc->playback_get_position())
                                      .set("duration", length())
                                      .set("canSeek", pc->playback_can_seek())
                                      .set("hostTime", now_ms()));
}

class PlaybackEvents : public play_callback_static {
public:
    unsigned get_flags() override { return flag_on_playback_all | flag_on_volume_change; }
    void on_playback_starting(play_control::t_track_command cmd, bool paused) override {
        if (!active()) return;
        const char* c = cmd == playback_control::track_command_play   ? "play"
                        : cmd == playback_control::track_command_next ? "next"
                        : cmd == playback_control::track_command_prev ? "previous"
                        : cmd == playback_control::track_command_rand ? "random"
                                                                      : "unknown";
        emit("playback:starting", Json::object().set("command", c).set("paused", paused));
    }
    void on_playback_new_track(metadb_handle_ptr track) override {
        if (!active()) return;
        emit("playback:trackChanged", track_json(track));
        emit_state();
    }
    void on_playback_stop(play_control::t_stop_reason reason) override {
        if (!active()) return;
        const char* r = reason == playback_control::stop_reason_user                ? "user"
                        : reason == playback_control::stop_reason_eof               ? "eof"
                        : reason == playback_control::stop_reason_starting_another ? "starting_another"
                        : reason == playback_control::stop_reason_shutting_down    ? "shutting_down"
                                                                                    : "unknown";
        emit("playback:stopped", Json::object().set("reason", r));
        if (reason != playback_control::stop_reason_starting_another) emit_state();
    }
    void on_playback_seek(double time) override {
        if (!active()) return;
        emit("playback:seeked", Json::object().set("position", time).set("hostTime", now_ms()));
        emit_state();
    }
    void on_playback_pause(bool paused) override {
        if (!active()) return;
        emit("playback:paused", Json::object().set("paused", paused));
        emit_state();
    }
    void on_playback_edited(metadb_handle_ptr track) override {
        if (active()) emit("playback:edited", track_json(track));
    }
    void on_playback_dynamic_info(const file_info& info) override {
        if (!active()) return;
        const char* br = info.info_get("bitrate");
        Json d = Json::object().set("bitrate", br ? std::atoll(br) : 0LL);
        if (const char* st = info.meta_get("title", 0)) d.set("streamTitle", st);
        emit("playback:dynamicInfo", d);
    }
    void on_playback_dynamic_info_track(const file_info& info) override {
        if (!active()) return;
        Json d = Json::object();
        if (const char* a = info.meta_get("artist", 0)) d.set("artist", a);
        if (const char* t = info.meta_get("title", 0)) d.set("title", t);
        emit("playback:dynamicInfoTrack", d);
    }
    void on_playback_time(double time) override {
        if (subscribed("playback:time")) emit("playback:time", Json::object().set("position", time));
    }
    void on_volume_change(float) override {
        if (active()) emit("playback:volumeChanged", volume_json());
    }
};
FB2K_SERVICE_FACTORY(PlaybackEvents);

class OrderEvents : public playlist_callback_static {
public:
    unsigned get_flags() override { return flag_on_playback_order_changed; }
    void on_playback_order_changed(t_size idx) override {
        if (active()) emit("playback:orderChanged", Json::object().set("orderIndex", num(idx)).set("order", num(idx)));
    }
    void on_items_added(t_size, t_size, metadb_handle_list_cref, const bit_array&) override {}
    void on_items_reordered(t_size, const t_size*, t_size) override {}
    void on_items_removing(t_size, const bit_array&, t_size, t_size) override {}
    void on_items_removed(t_size, const bit_array&, t_size, t_size) override {}
    void on_items_selection_change(t_size, const bit_array&, const bit_array&) override {}
    void on_item_focus_change(t_size, t_size, t_size) override {}
    void on_items_modified(t_size, const bit_array&) override {}
    void on_items_modified_fromplayback(t_size, const bit_array&, play_control::t_display_level) override {}
    void on_items_replaced(t_size, const bit_array&, const pfc::list_base_const_t<t_on_items_replaced_entry>&) override {}
    void on_item_ensure_visible(t_size, t_size) override {}
    void on_playlist_activate(t_size, t_size) override {}
    void on_playlist_created(t_size, const char*, t_size) override {}
    void on_playlists_reorder(const t_size*, t_size) override {}
    void on_playlists_removing(const bit_array&, t_size, t_size) override {}
    void on_playlists_removed(const bit_array&, t_size, t_size) override {}
    void on_playlist_renamed(t_size, const char*, t_size) override {}
    void on_default_format_changed() override {}
    void on_playlist_locked(t_size, bool) override {}
};
FB2K_SERVICE_FACTORY(OrderEvents);

int g_stopAfter = -1;

}

void gf_playback_tick();

void playback_tick() {
    if (!active()) return;
    gf_playback_tick();
    auto pc = playback_control::get();
    if (subscribed("playback:timeHighRes") && pc->is_playing() && !pc->is_paused())
        emit("playback:timeHighRes", Json::object().set("position", pc->playback_get_position()).set("hostTime", now_ms()));
    const int sac = pc->get_stop_after_current() ? 1 : 0;
    if (g_stopAfter >= 0 && sac != g_stopAfter) emit("playback:stopAfterCurrentChanged", Json::object().set("enabled", sac == 1));
    g_stopAfter = sac;
}

JSP_WEB_API(register_playback) {
    def("playback.play", [](const Call&) {
        auto pc = playback_control::get();
        if (pc->is_paused()) pc->pause(false);
        else if (!pc->is_playing()) pc->start();
        return Json();
    });
    def("playback.pause", [](const Call&) {
        auto pc = playback_control::get();
        if (pc->is_playing() && !pc->is_paused()) pc->pause(true);
        return Json();
    });
    def("playback.playOrPause", [](const Call&) {
        auto pc = playback_control::get();
        if (!pc->is_playing()) {
            pc->start();
            return Json::object().set("isPlaying", true);
        }
        pc->play_or_pause();
        return Json::object().set("isPlaying", !pc->is_paused());
    });
    def("playback.stop", [](const Call&) {
        playback_control::get()->stop();
        return Json();
    });
    def("playback.next", [](const Call&) {
        playback_control::get()->start(playback_control::track_command_next);
        return Json();
    });
    def("playback.previous", [](const Call&) {
        playback_control::get()->start(playback_control::track_command_prev);
        return Json();
    });
    def("playback.random", [](const Call&) {
        playback_control::get()->start(playback_control::track_command_rand);
        return Json();
    });
    def("playback.getState", [](const Call&) {
        auto pc = playback_control::get();
        return Json::object().set("state", state_name()).set("canSeek", pc->playback_can_seek()).set("canPause", pc->is_playing());
    });
    def("playback.getPosition", [](const Call&) { return position_json(); });
    def("playback.setPosition", [](const Call& c) {
        auto pc = playback_control::get();
        const double target = c.number("position");
        const double old = pc->playback_get_position();
        const double len = length();
        const double actual = std::clamp(target, 0.0, len > 0 ? len : std::max(0.0, target));
        pc->playback_seek(actual);
        metadb_handle_ptr h;
        pc->get_now_playing(h);
        return Json::object()
            .set("requestedPosition", target)
            .set("actualPosition", actual)
            .set("oldPosition", old)
            .set("newPosition", pc->playback_get_position())
            .set("hostTime", now_ms())
            .set("duration", len)
            .set("subsong", num(h.is_valid() ? h->get_subsong_index() : 0u));
    });
    def("playback.getVolume", [](const Call&) { return volume_json(); });
    def("playback.setVolume", [](const Call& c) {
        playback_control::get()->set_volume(volume_db(std::clamp(c.number("volume", 100), 0.0, 100.0)));
        return Json();
    });
    def("playback.toggleMute", [](const Call&) {
        auto pc = playback_control::get();
        pc->volume_mute_toggle();
        return Json::object().set("muted", pc->is_muted());
    });
    def("playback.getCurrentTrack", [](const Call&) {
        metadb_handle_ptr h;
        if (!playback_control::get()->get_now_playing(h)) return Json::object().set("found", false);
        return Json::object().set("found", true).set("track", track_json(h));
    });
    def("playback.getPlaybackOrder", [](const Call&) { return order_json(); });
    def("playback.setPlaybackOrder", [](const Call& c) {
        auto pm = playlist_manager::get();
        t_size idx = pfc_infinite;
        if (c.has("order")) idx = (t_size)c.integer("order", -1);
        else if (c.has("name")) {
            const std::string want = c.str("name");
            for (t_size i = 0; i < pm->playback_order_get_count(); i++)
                if (order_name(i) == want) {
                    idx = i;
                    break;
                }
        }
        if (idx >= pm->playback_order_get_count()) fail("INVALID_PARAMS", "unknown playback order");
        pm->playback_order_set_active(idx);
        return Json::object().set("order", num(idx)).set("orderName", order_name(idx));
    });
    def("playback.getStopAfterCurrent", [](const Call&) { return Json::object().set("enabled", playback_control::get()->get_stop_after_current()); });
    def("playback.toggleStopAfterCurrent", [](const Call&) {
        auto pc = playback_control::get();
        pc->set_stop_after_current(!pc->get_stop_after_current());
        playback_tick();
        return Json::object().set("enabled", pc->get_stop_after_current());
    });
    def("playback.getCurrentTrackIndex", [](const Call& c) { return location_json(c.flag("includeTrackInfo")); });
}


namespace {

Json gf_state() {
    auto pc = playback_control::get();
    metadb_handle_ptr h;
    const bool now = pc->get_now_playing(h);
    Json s = Json::object()
                 .set("state", state_name())
                 .set("position", pc->playback_get_position())
                 .set("duration", length())
                 .set("rate", pc->is_playing() && !pc->is_paused() ? playback_rate() : 1.0)
                 .set("volumeDb", (double)(pc->is_muted() ? -100.0f : pc->get_volume()))
                 .set("stopAfterCurrent", pc->get_stop_after_current())
                 .set("track", now ? gf_track(h) : Json());
    t_size pl = pfc_infinite, idx = pfc_infinite;
    if (playlist_manager::get()->get_playing_item_location(&pl, &idx)) s.set("playing", Json::object().set("playlist", playlist_guid(pl)).set("index", num(idx)));
    else s.set("playing", nullptr);
    return s;
}

Json gf_orders() {
    auto pm = playlist_manager::get();
    Json names = Json::array();
    for (t_size i = 0; i < pm->playback_order_get_count(); i++) names.push(pm->playback_order_get_name(i));
    const t_size active = pm->playback_order_get_active();
    return Json::object().set("orders", names).set("active", active < pm->playback_order_get_count() ? pm->playback_order_get_name(active) : "");
}

void gf_emit(const char* event, Json payload) {
    if (subscribed(event)) emit(event, payload);
}

class GfPlaybackEvents : public play_callback_static {
public:
    unsigned get_flags() override { return flag_on_playback_all | flag_on_volume_change; }
    void on_playback_starting(play_control::t_track_command, bool) override {}
    void on_playback_new_track(metadb_handle_ptr track) override {
        gf_emit("playback.trackChanged", Json::object().set("track", gf_track(track)));
        gf_emit("playback.state", Json::object().set("state", "playing"));
    }
    void on_playback_stop(play_control::t_stop_reason reason) override {
        const char* r = reason == playback_control::stop_reason_starting_another ? "another" : reason == playback_control::stop_reason_eof ? "end" : "user";
        gf_emit("playback.state", Json::object().set("state", "stopped").set("reason", r));
    }
    void on_playback_seek(double time) override { gf_emit("playback.seeked", Json::object().set("position", time)); }
    void on_playback_pause(bool paused) override { gf_emit("playback.state", Json::object().set("state", paused ? "paused" : "playing")); }
    void on_playback_edited(metadb_handle_ptr track) override { gf_emit("playback.edited", Json::object().set("track", gf_track(track))); }
    void on_playback_dynamic_info(const file_info&) override {}
    void on_playback_dynamic_info_track(const file_info& info) override {
        gf_emit("playback.dynamicInfo", Json::object().set("title", meta_first(info, "title")).set("artist", meta_first(info, "artist")));
    }
    void on_playback_time(double) override {}
    void on_volume_change(float) override {
        auto pc = playback_control::get();
        gf_emit("playback.volume", Json::object().set("volumeDb", (double)(pc->is_muted() ? -100.0f : pc->get_volume())));
    }
};
FB2K_SERVICE_FACTORY(GfPlaybackEvents);

class GfOrderEvents : public playlist_callback_static {
public:
    unsigned get_flags() override { return flag_on_playback_order_changed; }
    void on_playback_order_changed(t_size idx) override {
        auto pm = playlist_manager::get();
        if (idx < pm->playback_order_get_count()) gf_emit("playback.order", Json::object().set("order", pm->playback_order_get_name(idx)));
    }
    void on_items_added(t_size, t_size, metadb_handle_list_cref, const bit_array&) override {}
    void on_items_reordered(t_size, const t_size*, t_size) override {}
    void on_items_removing(t_size, const bit_array&, t_size, t_size) override {}
    void on_items_removed(t_size, const bit_array&, t_size, t_size) override {}
    void on_items_selection_change(t_size, const bit_array&, const bit_array&) override {}
    void on_item_focus_change(t_size, t_size, t_size) override {}
    void on_items_modified(t_size, const bit_array&) override {}
    void on_items_modified_fromplayback(t_size, const bit_array&, play_control::t_display_level) override {}
    void on_items_replaced(t_size, const bit_array&, const pfc::list_base_const_t<t_on_items_replaced_entry>&) override {}
    void on_item_ensure_visible(t_size, t_size) override {}
    void on_playlist_activate(t_size, t_size) override {}
    void on_playlist_created(t_size, const char*, t_size) override {}
    void on_playlists_reorder(const t_size*, t_size) override {}
    void on_playlists_removing(const bit_array&, t_size, t_size) override {}
    void on_playlists_removed(const bit_array&, t_size, t_size) override {}
    void on_playlist_renamed(t_size, const char*, t_size) override {}
    void on_default_format_changed() override {}
    void on_playlist_locked(t_size, bool) override {}
};
FB2K_SERVICE_FACTORY(GfOrderEvents);

int g_gfTick = 0, g_gfStopAfter = -1;

}

void gf_playback_tick() {
    auto pc = playback_control::get();
    if (++g_gfTick % 2 == 0 && pc->is_playing() && !pc->is_paused()) gf_emit("playback.position", Json::object().set("position", pc->playback_get_position()).set("rate", playback_rate()));
    const int sac = pc->get_stop_after_current() ? 1 : 0;
    if (g_gfStopAfter >= 0 && sac != g_gfStopAfter) gf_emit("playback.stopAfterCurrent", Json::object().set("enabled", sac == 1));
    g_gfStopAfter = sac;
}

JSP_WEB_API(register_gf_playback) {
    def("gf/playback.getState", [](const Call&) { return gf_state(); });
    def("gf/playback.setVolume", [](const Call& c) {
        auto pc = playback_control::get();
        const float db = c.has("db") ? (float)std::clamp(c.number("db"), -100.0, 0.0) : volume_db(std::clamp(c.number("percent", 100), 0.0, 100.0));
        if (pc->is_muted() && db > -100) pc->volume_mute_toggle();
        pc->set_volume(db);
        return Json::object().set("volumeDb", (double)pc->get_volume());
    });
    def("gf/playback.orders", [](const Call&) { return gf_orders(); });
    def("gf/playback.setOrder", [](const Call& c) {
        auto pm = playlist_manager::get();
        const std::string want = c.required("order");
        for (t_size i = 0; i < pm->playback_order_get_count(); i++)
            if (want == pm->playback_order_get_name(i)) {
                pm->playback_order_set_active(i);
                return Json::object().set("order", want);
            }
        fail("NOT_FOUND", "no such playback order");
    });
    def("gf/playback.setStopAfterCurrent", [](const Call& c) {
        playback_control::get()->set_stop_after_current(c.flag("enabled"));
        return Json::object().set("enabled", c.flag("enabled"));
    });
    def("gf/playback.play", [](const Call&) {
        auto pc = playback_control::get();
        if (pc->is_paused()) pc->pause(false);
        else if (!pc->is_playing()) pc->start();
        return gf_state();
    });
    def("gf/playback.pause", [](const Call& c) {
        auto pc = playback_control::get();
        pc->pause(c.has("paused") ? c.flag("paused") : true);
        return gf_state();
    });
    def("gf/playback.playPause", [](const Call&) {
        auto pc = playback_control::get();
        if (!pc->is_playing()) pc->start();
        else pc->play_or_pause();
        return gf_state();
    });
    def("gf/playback.stop", [](const Call&) {
        playback_control::get()->stop();
        return Json();
    });
    def("gf/playback.next", [](const Call&) {
        playback_control::get()->start(playback_control::track_command_next);
        return Json();
    });
    def("gf/playback.previous", [](const Call&) {
        playback_control::get()->start(playback_control::track_command_prev);
        return Json();
    });
    def("gf/playback.seek", [](const Call& c) {
        auto pc = playback_control::get();
        pc->playback_seek(std::max(0.0, c.number("position")));
        return Json::object().set("position", pc->playback_get_position());
    });
}

}
