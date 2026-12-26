#include "web/host.h"
#include "core/panel.h"
#include "core/settings.h"
#include "core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace jsp::web {

namespace {

advconfig_entry::ptr find_adv(const std::string& guid) {
    GUID g;
    if (!parse_guid(guid, g)) fail("INVALID_PARAMS", "invalid guid");
    for (auto e : advconfig_entry::enumerate())
        if (e->get_guid() == g) return e;
    fail("NOT_FOUND", "no such entry");
}

std::string adv_type(const advconfig_entry::ptr& e) {
    advconfig_branch::ptr b;
    advconfig_entry_checkbox::ptr cb;
    advconfig_entry_string::ptr s;
    if (e->cast(b)) return "branch";
    if (e->cast(cb)) return cb->is_radio() ? "radio" : "checkbox";
    if (e->cast(s)) return (s->get_flags() & advconfig_entry_string::flag_is_integer) ? "integer" : "string";
    return "unknown";
}

Json sorted_by_priority(std::vector<std::pair<double, Json>> rows) {
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    Json out = Json::array();
    for (auto& r : rows) out.push(std::move(r.second));
    return out;
}

Json adv_json(const advconfig_entry::ptr& e, const std::vector<advconfig_entry::ptr>& all, int depth) {
    pfc::string8 name;
    e->get_name(name);
    const std::string type = adv_type(e);
    Json d = Json::object().set("name", name.c_str()).set("guid", guid_string(e->get_guid())).set("sortPriority", e->get_sort_priority()).set("type", type);
    advconfig_entry_checkbox::ptr cb;
    advconfig_entry_string::ptr s;
    if (e->cast(cb)) {
        d.set("value", cb->get_state());
        advconfig_entry_checkbox_v2::ptr v2;
        if (cb->cast(v2)) d.set("defaultValue", v2->get_default_state());
    } else if (e->cast(s)) {
        pfc::string8 v;
        s->get_state(v);
        d.set("value", v.c_str());
        advconfig_entry_string_v2::ptr v2;
        if (s->cast(v2)) {
            pfc::string8 dv;
            v2->get_default_state(dv);
            d.set("defaultValue", dv.c_str());
        }
        const t_uint32 f = s->get_flags();
        d.set("isSigned", (f & advconfig_entry_string::flag_is_signed) != 0)
            .set("isFilePath", (f & advconfig_entry_string::flag_is_file_path) != 0)
            .set("isFolderPath", (f & advconfig_entry_string::flag_is_folder_path) != 0);
    } else if (type == "branch") {
        std::vector<std::pair<double, Json>> kids;
        if (depth < 11) {
            const GUID me = e->get_guid();
            for (auto& c : all)
                if (c->get_parent() == me) kids.push_back({ c->get_sort_priority(), adv_json(c, all, depth + 1) });
        }
        d.set("children", sorted_by_priority(std::move(kids)));
    }
    return d;
}

const char* source_name(t_uint32 m) {
    switch (m) {
    case t_replaygain_config::source_mode_track: return "track";
    case t_replaygain_config::source_mode_album: return "album";
    case t_replaygain_config::source_mode_byPlaybackOrder: return "auto";
    default: return "none";
    }
}

const char* processing_name(t_uint32 m) {
    switch (m) {
    case t_replaygain_config::processing_mode_gain: return "gain";
    case t_replaygain_config::processing_mode_gain_and_peak: return "gain_and_peak";
    case t_replaygain_config::processing_mode_peak: return "peak";
    default: return "none";
    }
}

Json queue_item_json(const t_playback_queue_item& q, t_size i) {
    auto pm = playlist_manager::get();
    metadb_handle_ptr at;
    const bool located = q.m_playlist != pfc_infinite && q.m_playlist < pm->get_playlist_count() && pm->playlist_get_item_handle(at, q.m_playlist, q.m_item) &&
                         at == q.m_handle;
    return track_json(q.m_handle)
        .set("queueIndex", num(i))
        .set("playlist", located ? num(q.m_playlist) : Json())
        .set("playlistGuid", located ? Json(playlist_guid(q.m_playlist)) : Json())
        .set("playlistItem", located ? num(q.m_item) : Json());
}

uint64_t g_queueVersion = 0;

std::string queue_version() { return "queue:" + std::to_string(g_queueVersion); }

class QueueEvents : public playback_queue_callback {
public:
    void on_changed(t_change_origin origin) override {
        g_queueVersion++;
        if (!active()) return;
        const char* o = origin == changed_user_added       ? "user_added"
                        : origin == changed_user_removed   ? "user_removed"
                        : origin == changed_playback_advance ? "playback_advance"
                                                           : "unknown";
        emit("playback:queueChanged",
             Json::object().set("origin", o).set("count", num(playlist_manager::get()->queue_get_count())).set("contentVersion", queue_version()));
    }
};
FB2K_SERVICE_FACTORY(QueueEvents);

t_size queue_playlist() {
    auto pm = playlist_manager::get();
    const char* name = "[WebView Queue]";
    t_size idx = pm->find_playlist(name);
    if (idx == pfc_infinite) idx = pm->create_playlist(name, pfc_infinite, pfc_infinite);
    return idx;
}

std::string stat(const metadb_handle_ptr& h, const char* tf) {
    std::string v = eval_tf(h, compile_tf(tf));
    return v == "?" || v == "N/A" ? std::string() : v;
}

dsp_config_manager_v2::ptr presets() {
    dsp_config_manager_v2::ptr m;
    dsp_config_manager_v2::tryGet(m);
    return m;
}

Json preset_list(Json& selected) {
    Json out = Json::array();
    selected = -1;
    auto m = presets();
    if (!m.is_valid()) return out;
    const size_t sel = m->get_selected_preset();
    for (size_t i = 0, n = m->get_preset_count(); i < n; i++) {
        pfc::string8 name;
        m->get_preset_name(i, name);
        out.push(Json::object().set("index", num(i)).set("name", name.c_str()).set("isActive", i == sel));
        if (i == sel) selected = num(i);
    }
    return out;
}

void select_preset(const Call& c) {
    auto m = presets();
    if (!m.is_valid()) fail("NOT_SUPPORTED", "DSP presets are not available here");
    size_t idx = c.has("index") ? (size_t)c.integer("index", -1) : SIZE_MAX;
    if (idx == SIZE_MAX && c.has("name")) {
        const std::string want = c.str("name");
        for (size_t i = 0, n = m->get_preset_count(); i < n; i++) {
            pfc::string8 name;
            m->get_preset_name(i, name);
            if (want == name.c_str()) idx = i;
        }
    }
    if (idx >= m->get_preset_count()) fail("NOT_FOUND", "no such preset");
    m->select_preset(idx);
}

AsyncHandler replaygain_get() {
    return [](const Call& c, Reply reply) {
        const Json paths = c.array("paths");
        background(
            [paths] {
                Json rows = Json::array();
                char buf[32];
                for (const Json& p : paths.items()) {
                    const std::string path = p.is_string() ? p.as_string() : std::string();
                    const metadb_handle_ptr h = path.empty() ? metadb_handle_ptr() : handle_from(path);
                    metadb_info_container::ptr ic;
                    if (!h.is_valid() || !h->get_info_ref(ic)) {
                        rows.push(Json::object().set("path", path).set("success", false).set("error", "the file cannot be read"));
                        continue;
                    }
                    const replaygain_info rg = ic->info().get_replaygain();
                    Json r = Json::object().set("path", path).set("success", true);
                    bool any = false;
                    auto gain = [&](const char* raw, const char* text, float v) {
                        any = true;
                        std::snprintf(buf, sizeof buf, "%.2f dB", v);
                        r.set(raw, (double)v).set(text, buf);
                    };
                    auto peak = [&](const char* raw, const char* text, float v) {
                        any = true;
                        std::snprintf(buf, sizeof buf, "%.6f", v);
                        r.set(raw, (double)v).set(text, buf);
                    };
                    if (rg.is_track_gain_present()) gain("trackGainRaw", "trackGain", rg.m_track_gain);
                    if (rg.is_track_peak_present()) peak("trackPeakRaw", "trackPeak", rg.m_track_peak);
                    if (rg.is_album_gain_present()) gain("albumGainRaw", "albumGain", rg.m_album_gain);
                    if (rg.is_album_peak_present()) peak("albumPeakRaw", "albumPeak", rg.m_album_peak);
                    rows.push(r.set("hasReplayGain", any));
                }
                return Json::object().set("count", num(rows.items().size())).set("results", rows);
            },
            reply);
    };
}

}

JSP_WEB_API(register_config) {
    def("config.getOutputDevices", [](const Call&) {
        auto om = output_manager_v2::get();
        const outputCoreConfig_t cur = om->getCoreConfig();
        Json devs = Json::array();
        om->listDevices([&](const char* name, const GUID& out, const GUID& dev) {
            const std::string d = guid_string(dev);
            devs.push(Json::object().set("name", name).set("id", d).set("outputId", guid_string(out)).set("deviceId", d).set("isCurrent", out == cur.m_output && dev == cur.m_device));
        });
        return Json::object().set("count", num(devs.items().size())).set("devices", devs);
    });
    def("config.getOutputConfig", [](const Call&) {
        auto om = output_manager_v2::get();
        const outputCoreConfig_t cur = om->getCoreConfig();
        Json d = Json::object()
                     .set("outputId", guid_string(cur.m_output))
                     .set("deviceId", guid_string(cur.m_device))
                     .set("bufferLength", cur.m_buffer_length)
                     .set("bitDepth", (int)cur.m_bitDepth)
                     .set("useDither", (cur.m_flags & outputCoreConfig_t::flagUseDither) != 0)
                     .set("useFades", (cur.m_flags & outputCoreConfig_t::flagUseFades) != 0);
        om->listDevices([&](const char* name, const GUID& out, const GUID& dev) {
            if (out == cur.m_output && dev == cur.m_device) d.set("deviceName", name);
        });
        return d;
    });
    def("config.setOutputDevice", [](const Call& c) {
        GUID out, dev;
        if (!parse_guid(c.required("outputId"), out) || !parse_guid(c.required("deviceId"), dev)) fail("INVALID_PARAMS", "invalid GUID");
        output_manager_v2::get()->setCoreConfigDevice(out, dev);
        return Json();
    });
    def("config.setOutputBuffer", [](const Call& c) {
        const double secs = c.has("milliseconds") ? c.number("milliseconds") / 1000.0 : c.number("bufferLength", -1);
        if (secs < 0.05 || secs > 20) fail("INVALID_PARAMS", "buffer length out of range");
        auto om = output_manager_v2::get();
        outputCoreConfig_t cfg = om->getCoreConfig();
        cfg.m_buffer_length = secs;
        om->setCoreConfig(cfg);
        return Json();
    });
    def("config.getAdvancedConfig", [](const Call& c) {
        std::vector<advconfig_entry::ptr> all;
        for (auto e : advconfig_entry::enumerate()) all.push_back(e);
        GUID parent = advconfig_entry::guid_root;
        const std::string p = c.str("parentGuid");
        if (!p.empty() && !parse_guid(p, parent)) fail("INVALID_PARAMS", "invalid parentGuid");
        std::vector<std::pair<double, Json>> rows;
        for (auto& e : all)
            if (e->get_parent() == parent) rows.push_back({ e->get_sort_priority(), adv_json(e, all, 0) });
        const size_t n = rows.size();
        return Json::object().set("entries", sorted_by_priority(std::move(rows))).set("count", num(n));
    });
    def("config.getAdvancedConfigValue", [](const Call& c) {
        const std::string g = c.required("guid");
        auto e = find_adv(g);
        pfc::string8 name;
        e->get_name(name);
        const std::string type = adv_type(e);
        Json value;
        advconfig_entry_checkbox::ptr cb;
        advconfig_entry_string::ptr s;
        if (e->cast(cb)) value = cb->get_state();
        else if (e->cast(s)) {
            pfc::string8 v;
            s->get_state(v);
            value = type == "integer" ? Json(std::atoll(v.c_str())) : Json(v.c_str());
        }
        return Json::object().set("name", name.c_str()).set("guid", g).set("type", type).set("value", value);
    });
    def("config.setAdvancedConfigValue", [](const Call& c) {
        auto e = find_adv(c.required("guid"));
        const Json& v = c["value"];
        advconfig_entry_checkbox::ptr cb;
        advconfig_entry_string::ptr s;
        if (e->cast(cb)) {
            if (!v.is_bool()) fail("INVALID_PARAMS", "a boolean is expected");
            cb->set_state(v.as_bool());
        } else if (e->cast(s)) {
            if (!v.is_string() && !v.is_number()) fail("INVALID_PARAMS", "a string or a number is expected");
            s->set_state(c.str("value").c_str());
        } else {
            fail("INVALID_PARAMS", "the entry holds no value");
        }
        return Json();
    });
    def("config.resetAdvancedConfig", [](const Call& c) {
        find_adv(c.required("guid"))->reset();
        return Json();
    });
    def("config.getComponents", [](const Call&) {
        Json out = Json::array();
        for (auto cv : componentversion::enumerate()) {
            pfc::string8 name, ver, file;
            cv->get_component_name(name);
            cv->get_component_version(ver);
            cv->get_file_name(file);
            Json d = Json::object().set("name", name.c_str()).set("version", ver.c_str());
            if (file.length()) d.set("filename", file.c_str()).set("fileName", file.c_str());
            out.push(d);
        }
        return Json::object().set("count", num(out.items().size())).set("components", out);
    });
    def("config.getLibraryStatus", [](const Call&) {
        auto lm = library_manager::get();
        metadb_handle_list l;
        lm->get_all_items(l);
        l.add_items(navidrome_library_items());
        bool init = true;
        library_manager_v4::ptr v4;
        if (lm->cast(v4)) init = v4->is_initialized();
        return Json::object().set("enabled", lm->is_library_enabled() || navidrome_in_library()).set("itemCount", num(l.get_count())).set("initialized", init);
    });
    def("config.showLibraryPreferences", [](const Call&) {
        library_manager::get()->show_preferences();
        return Json();
    });
    def("config.getDspPresets", [](const Call&) {
        Json selected;
        Json list = preset_list(selected);
        return Json::object().set("count", num(list.items().size())).set("presets", list);
    });
    def("config.getActiveDspPreset", [](const Call&) {
        Json selected;
        Json list = preset_list(selected);
        for (const Json& p : list.items())
            if (p["isActive"].as_bool()) return Json::object().set("index", p["index"]).set("name", p["name"]).set("isActive", true);
        return Json::object().set("index", nullptr).set("name", nullptr).set("isActive", false);
    });
    def("config.setActiveDspPreset", [](const Call& c) {
        select_preset(c);
        return Json();
    });
    def("dsp.getPresets", [](const Call&) {
        Json selected;
        Json list = preset_list(selected);
        return Json::object().set("count", num(list.items().size())).set("presets", list).set("selectedIndex", selected);
    });
    def("dsp.getChain", [](const Call&) {
        dsp_chain_config_impl chain;
        dsp_config_manager::get()->get_core_settings(chain);
        Json dsps = Json::array();
        for (t_size i = 0; i < chain.get_count(); i++) {
            const GUID g = chain.get_item(i).get_owner();
            pfc::string8 name;
            if (!dsp_entry::g_name_from_guid(name, g)) name = guid_string(g).c_str();
            dsps.push(Json::object().set("name", name.c_str()).set("guid", guid_string(g)));
        }
        Json selected;
        Json list = preset_list(selected);
        Json active;
        for (const Json& p : list.items())
            if (p["isActive"].as_bool()) active = p["name"];
        return Json::object().set("dsps", dsps).set("activePreset", active).set("activePresetIndex", selected);
    });
    def("dsp.applyPreset", [](const Call& c) {
        select_preset(c);
        return Json();
    });
    auto getBool = [](const GUID& g) {
        return [g](const Call&) {
            const bool v = config_object::g_get_data_bool_simple(g, false);
            return Json::object().set("enabled", v).set("value", v);
        };
    };
    auto setBool = [](const GUID& g) {
        return [g](const Call& c) {
            const bool v = c.flag("enabled");
            config_object::g_set_data_bool(g, v);
            return Json::object().set("enabled", v);
        };
    };
    def("config.getCursorFollowPlayback", getBool(standard_config_objects::bool_cursor_follows_playback));
    def("config.setCursorFollowPlayback", setBool(standard_config_objects::bool_cursor_follows_playback));
    def("config.getPlaybackFollowCursor", getBool(standard_config_objects::bool_playback_follows_cursor));
    def("config.setPlaybackFollowCursor", setBool(standard_config_objects::bool_playback_follows_cursor));

    def("queue.get", [](const Call&) {
        pfc::list_t<t_playback_queue_item> q;
        playlist_manager::get()->queue_get_contents(q);
        Json items = Json::array();
        for (t_size i = 0; i < q.get_count(); i++) items.push(queue_item_json(q[i], i));
        return Json::object().set("count", num(q.get_count())).set("items", items).set("contentVersion", queue_version());
    });
    def("queue.add", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        Json rows = c.array("tracks");
        if (rows.items().empty() && c.has("track")) rows = Json::array().push(c.integer("track"));
        const t_size n = pm->playlist_get_item_count(r.index);
        t_size added = 0;
        for (const Json& v : rows.items()) {
            if (!v.is_number()) continue;
            if (v.as_number() < 0) fail("INVALID_PARAMS", "negative position");
            if ((t_size)v.as_number() >= n) continue;
            pm->queue_add_item_playlist(r.index, (t_size)v.as_number());
            added++;
        }
        if (!added) fail("INVALID_INDEX", "no position is in range");
        return Json::object().set("addedCount", num(added)).set("queueCount", num(pm->queue_get_count()));
    });
    def_async("queue.addPaths", [](const Call& c, Reply reply) {
        const t_size target = c.flag("useQueuePlaylist", true) ? queue_playlist() : resolve_playlist(c).index;
        check_unlocked(target, playlist_lock::filter_add);
        const Json paths = c.array("paths");
        const std::string guid = playlist_guid(target);
        add_locations(paths, [=](metadb_handle_list_cref items) {
            auto pm = playlist_manager::get();
            const t_size pl = find_playlist(guid);
            if (pl == pfc_infinite) return reply(error_envelope("NOT_FOUND", "the playlist was removed"));
            const t_size base = pm->playlist_get_item_count(pl);
            pm->playlist_add_items(pl, items, pfc::bit_array_false());
            const t_size added = pm->playlist_get_item_count(pl) - base;
            for (t_size i = 0; i < added; i++) pm->queue_add_item_playlist(pl, base + i);
            const t_size requested = paths.items().size();
            reply(Json::object()
                      .set("addedCount", num(added))
                      .set("invalidCount", num(requested > added ? requested - added : 0))
                      .set("playlist", num(pl))
                      .set("playlistGuid", guid)
                      .set("queueCount", num(pm->queue_get_count())));
        });
    });
    def("queue.clear", [](const Call&) {
        auto pm = playlist_manager::get();
        const t_size n = pm->queue_get_count();
        pm->queue_flush();
        return Json::object().set("clearedCount", num(n));
    });

    def("replaygain.getSettings", [](const Call&) {
        const t_replaygain_config cfg = replaygain_manager::get()->get_core_settings();
        return Json::object()
            .set("sourceMode", source_name(cfg.m_source_mode))
            .set("processingMode", processing_name(cfg.m_processing_mode))
            .set("preampWithRg", (double)cfg.m_preamp_with_rg)
            .set("preampWithoutRg", (double)cfg.m_preamp_without_rg)
            .set("active", cfg.m_source_mode != t_replaygain_config::source_mode_none && cfg.m_processing_mode != t_replaygain_config::processing_mode_none);
    });
    def("replaygain.setMode", [](const Call& c) {
        auto rm = replaygain_manager::get();
        t_replaygain_config cfg = rm->get_core_settings();
        const t_replaygain_config before = cfg;
        if (c.has("sourceMode")) {
            const std::string s = c.str("sourceMode");
            if (s == "none") cfg.m_source_mode = t_replaygain_config::source_mode_none;
            else if (s == "track") cfg.m_source_mode = t_replaygain_config::source_mode_track;
            else if (s == "album") cfg.m_source_mode = t_replaygain_config::source_mode_album;
            else if (s == "auto" || s == "byPlaybackOrder") cfg.m_source_mode = t_replaygain_config::source_mode_byPlaybackOrder;
            else fail("INVALID_PARAMS", "unknown sourceMode");
        }
        if (c.has("processingMode")) {
            const std::string s = c.str("processingMode");
            if (s == "none") cfg.m_processing_mode = t_replaygain_config::processing_mode_none;
            else if (s == "gain") cfg.m_processing_mode = t_replaygain_config::processing_mode_gain;
            else if (s == "gain_and_peak") cfg.m_processing_mode = t_replaygain_config::processing_mode_gain_and_peak;
            else if (s == "peak") cfg.m_processing_mode = t_replaygain_config::processing_mode_peak;
            else fail("INVALID_PARAMS", "unknown processingMode");
        }
        const bool changed = cfg.m_source_mode != before.m_source_mode || cfg.m_processing_mode != before.m_processing_mode;
        Json modes = Json::object().set("sourceMode", source_name(cfg.m_source_mode)).set("processingMode", processing_name(cfg.m_processing_mode));
        if (changed) {
            rm->set_core_settings(cfg);
            emit("audio:replaygainModeChanged", modes);
        }
        return modes.set("changed", changed);
    });
    def("replaygain.setPreamp", [](const Call& c) {
        auto rm = replaygain_manager::get();
        t_replaygain_config cfg = rm->get_core_settings();
        const t_replaygain_config before = cfg;
        if (c.has("withRg")) cfg.m_preamp_with_rg = (float)std::clamp(c.number("withRg"), -20.0, 20.0);
        if (c.has("withoutRg")) cfg.m_preamp_without_rg = (float)std::clamp(c.number("withoutRg"), -20.0, 20.0);
        const bool changed = cfg.m_preamp_with_rg != before.m_preamp_with_rg || cfg.m_preamp_without_rg != before.m_preamp_without_rg;
        if (changed) rm->set_core_settings(cfg);
        return Json::object().set("withRg", (double)cfg.m_preamp_with_rg).set("withoutRg", (double)cfg.m_preamp_without_rg).set("changed", changed);
    });
    def_async("replaygain.get", replaygain_get());
    def("replaygain.clear", [](const Call& c) {
        const metadb_handle_list l = handles_from(c.array("paths"));
        if (!l.get_count()) return Json::object().set("clearedCount", 0);
        pfc::list_t<file_info_impl> infos;
        for (t_size i = 0; i < l.get_count(); i++) {
            file_info_impl fi;
            metadb_info_container::ptr ic;
            if (l[i]->get_info_ref(ic)) fi = ic->info();
            fi.set_replaygain(replaygain_info());
            infos.add_item(fi);
        }
        pfc::list_t<const file_info*> ptrs;
        for (t_size i = 0; i < infos.get_count(); i++) ptrs.add_item(&infos[i]);
        metadb_io_v2::get()->update_info_async_simple(l, ptrs, nullptr, metadb_io_v2::op_flag_delay_ui, nullptr);
        return Json::object().set("clearedCount", num(l.get_count()));
    });

    def("playcount.getBatch", [](const Call& c) {
        Json rows = Json::array();
        auto lm = library_manager::get();
        for (const Json& p : c.array("paths").items()) {
            const std::string path = p.is_string() ? p.as_string() : std::string();
            const metadb_handle_ptr h = path.empty() ? metadb_handle_ptr() : handle_from(path);
            if (!h.is_valid()) {
                rows.push(Json::object().set("path", path).set("success", false).set("error", "invalid path"));
                continue;
            }
            Json r = Json::object().set("path", path).set("success", true).set("playCount", std::atoll(stat(h, "[%play_count%]").c_str())).set("inLibrary", lm->is_item_in_library(h) || in_navidrome_library(h));
            for (const auto& [key, tf] : { std::pair{ "firstPlayed", "[%first_played%]" }, std::pair{ "lastPlayed", "[%last_played%]" }, std::pair{ "added", "[%added%]" }, std::pair{ "lastModified", "[%last_modified%]" } })
                if (const std::string v = stat(h, tf); !v.empty()) r.set(key, v);
            const long long rating = std::atoll(stat(h, "[%rating%]").c_str());
            if (rating >= 1 && rating <= 5) r.set("rating", rating);
            rows.push(r);
        }
        return Json::object().set("count", num(rows.items().size())).set("results", rows);
    });
}


namespace {

class GfQueueEvents : public playback_queue_callback {
public:
    void on_changed(t_change_origin origin) override {
        if (!subscribed("queue.changed")) return;
        emit("queue.changed", Json::object().set("origin", origin == changed_user_added ? "added" : origin == changed_user_removed ? "removed" : "advance"));
    }
};
FB2K_SERVICE_FACTORY(GfQueueEvents);

Json gf_queue_total() { return num(playlist_manager::get()->queue_get_count()); }

void requeue(const pfc::list_t<t_playback_queue_item>& items, const std::vector<t_size>& order) {
    auto pm = playlist_manager::get();
    pm->queue_flush();
    for (t_size i : order) {
        const t_playback_queue_item& q = items[i];
        metadb_handle_ptr at;
        if (q.m_playlist != pfc_infinite && q.m_playlist < pm->get_playlist_count() && pm->playlist_get_item_handle(at, q.m_playlist, q.m_item) && at == q.m_handle)
            pm->queue_add_item_playlist(q.m_playlist, q.m_item);
        else pm->queue_add_item(q.m_handle);
    }
}

Json gf_rg(const t_replaygain_config& cfg) {
    return Json::object()
        .set("source", source_name(cfg.m_source_mode))
        .set("processing", processing_name(cfg.m_processing_mode))
        .set("preampWithRg", (double)cfg.m_preamp_with_rg)
        .set("preampWithoutRg", (double)cfg.m_preamp_without_rg);
}

void gf_adv_flat(const advconfig_entry::ptr& e, Json& items) {
    pfc::string8 name;
    e->get_name(name);
    const std::string type = adv_type(e);
    Json d = Json::object()
                 .set("guid", guid_string(e->get_guid()))
                 .set("parent", guid_string(e->get_parent()))
                 .set("name", name.c_str())
                 .set("kind", type)
                 .set("order", e->get_sort_priority());
    advconfig_entry_checkbox::ptr cb;
    advconfig_entry_string::ptr s;
    if (e->cast(cb)) {
        d.set("value", cb->get_state());
        advconfig_entry_checkbox_v2::ptr v2;
        if (cb->cast(v2)) d.set("defaultValue", v2->get_default_state());
    } else if (e->cast(s)) {
        pfc::string8 v;
        s->get_state(v);
        d.set("value", type == "integer" ? Json(std::atoll(v.c_str())) : Json(v.c_str()));
        advconfig_entry_string_v2::ptr v2;
        if (s->cast(v2)) {
            pfc::string8 dv;
            v2->get_default_state(dv);
            d.set("defaultValue", type == "integer" ? Json(std::atoll(dv.c_str())) : Json(dv.c_str()));
        }
    }
    items.push(d);
}

Json adv_value(const advconfig_entry::ptr& e) {
    advconfig_entry_checkbox::ptr cb;
    advconfig_entry_string::ptr s;
    if (e->cast(cb)) return cb->get_state();
    if (e->cast(s)) {
        pfc::string8 v;
        s->get_state(v);
        return adv_type(e) == "integer" ? Json(std::atoll(v.c_str())) : Json(v.c_str());
    }
    return Json();
}

Json gf_follow() {
    return Json::object()
        .set("playbackFollowsCursor", config_object::g_get_data_bool_simple(standard_config_objects::bool_playback_follows_cursor, false))
        .set("cursorFollowsPlayback", config_object::g_get_data_bool_simple(standard_config_objects::bool_cursor_follows_playback, false));
}

}

JSP_WEB_API(register_gf_config) {
    def("gf/queue.list", [](const Call&) {
        pfc::list_t<t_playback_queue_item> q;
        auto pm = playlist_manager::get();
        pm->queue_get_contents(q);
        Json items = Json::array();
        for (t_size i = 0; i < q.get_count(); i++) {
            metadb_handle_ptr at;
            const bool located = q[i].m_playlist != pfc_infinite && q[i].m_playlist < pm->get_playlist_count() &&
                                 pm->playlist_get_item_handle(at, q[i].m_playlist, q[i].m_item) && at == q[i].m_handle;
            items.push(Json::object()
                           .set("track", gf_track(q[i].m_handle))
                           .set("playlist", located ? Json(playlist_guid(q[i].m_playlist)) : Json())
                           .set("index", located ? num(q[i].m_item) : Json()));
        }
        return Json::object().set("items", items);
    });
    def("gf/queue.add", [](const Call& c) {
        const metadb_handle_list l = gf_handles(c.array("tracks"));
        auto pm = playlist_manager::get();
        for (t_size i = 0; i < l.get_count(); i++) pm->queue_add_item(l[i]);
        return Json::object().set("added", num(l.get_count())).set("total", gf_queue_total());
    });
    def("gf/queue.addFromPlaylist", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = find_playlist(c.str("playlist"));
        if (pl == pfc_infinite) fail("NOT_FOUND", "no such playlist");
        const t_size n = pm->playlist_get_item_count(pl);
        size_t added = 0;
        for (const Json& v : c.array("indexes").items())
            if (v.is_number() && v.as_number() >= 0 && (t_size)v.as_number() < n) pm->queue_add_item_playlist(pl, (t_size)v.as_number()), added++;
        return Json::object().set("added", num(added)).set("total", gf_queue_total());
    });
    def("gf/queue.remove", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size n = pm->queue_get_count();
        pfc::bit_array_bittable mask(n);
        for (const Json& v : c.array("indexes").items())
            if (v.is_number() && v.as_number() >= 0 && (t_size)v.as_number() < n) mask.set((t_size)v.as_number(), true);
        pm->queue_remove_mask(mask);
        return Json::object().set("total", gf_queue_total());
    });
    def("gf/queue.reorder", [](const Call& c) {
        pfc::list_t<t_playback_queue_item> q;
        playlist_manager::get()->queue_get_contents(q);
        std::vector<t_size> order;
        std::vector<bool> seen(q.get_count());
        for (const Json& v : c.array("order").items()) {
            const t_size i = v.is_number() && v.as_number() >= 0 ? (t_size)v.as_number() : SIZE_MAX;
            if (i >= q.get_count() || seen[i]) fail("INVALID_PARAMS", "order must list every queue item once");
            seen[i] = true;
            order.push_back(i);
        }
        if (order.size() != q.get_count()) fail("INVALID_PARAMS", "order must list every queue item once");
        requeue(q, order);
        return Json::object().set("total", gf_queue_total());
    });
    def("gf/queue.clear", [](const Call&) {
        playlist_manager::get()->queue_flush();
        return Json();
    });

    def("gf/player.showConsole", [](const Call&) {
        standard_commands::run_main(standard_commands::guid_main_show_console);
        return Json();
    });
    def("gf/player.showPreferences", [](const Call& c) {
        if (c.str("page") == "library") library_manager::get()->show_preferences();
        else standard_commands::run_main(standard_commands::guid_main_preferences);
        return Json();
    });
    def("gf/player.outputs", [](const Call&) {
        auto om = output_manager_v2::get();
        const outputCoreConfig_t cur = om->getCoreConfig();
        Json devs = Json::array();
        om->listDevices([&](const char* name, const GUID& out, const GUID& dev) {
            devs.push(Json::object().set("name", name).set("output", guid_string(out)).set("device", guid_string(dev)));
        });
        return Json::object()
            .set("devices", devs)
            .set("output", guid_string(cur.m_output))
            .set("device", guid_string(cur.m_device))
            .set("bufferMs", std::round(cur.m_buffer_length * 1000));
    });
    def("gf/player.setOutput", [](const Call& c) {
        GUID out, dev;
        if (!parse_guid(c.required("output"), out) || !parse_guid(c.required("device"), dev)) fail("INVALID_PARAMS", "invalid GUID");
        output_manager_v2::get()->setCoreConfigDevice(out, dev);
        if (subscribed("player.outputChanged")) emit("player.outputChanged", Json::object());
        return Json();
    });
    def("gf/player.setBuffer", [](const Call& c) {
        auto om = output_manager_v2::get();
        outputCoreConfig_t cfg = om->getCoreConfig();
        cfg.m_buffer_length = std::clamp(c.number("ms", 1000), 50.0, 20000.0) / 1000.0;
        om->setCoreConfig(cfg);
        return Json();
    });
    def("gf/player.replayGain", [](const Call&) { return gf_rg(replaygain_manager::get()->get_core_settings()); });
    def("gf/player.setReplayGain", [](const Call& c) {
        auto rm = replaygain_manager::get();
        t_replaygain_config cfg = rm->get_core_settings();
        const std::string s = c.str("source"), p = c.str("processing");
        if (s == "none") cfg.m_source_mode = t_replaygain_config::source_mode_none;
        else if (s == "track") cfg.m_source_mode = t_replaygain_config::source_mode_track;
        else if (s == "album") cfg.m_source_mode = t_replaygain_config::source_mode_album;
        else if (s == "auto") cfg.m_source_mode = t_replaygain_config::source_mode_byPlaybackOrder;
        if (p == "none") cfg.m_processing_mode = t_replaygain_config::processing_mode_none;
        else if (p == "gain") cfg.m_processing_mode = t_replaygain_config::processing_mode_gain;
        else if (p == "gain_and_peak") cfg.m_processing_mode = t_replaygain_config::processing_mode_gain_and_peak;
        else if (p == "peak") cfg.m_processing_mode = t_replaygain_config::processing_mode_peak;
        if (c.has("preampWithRg")) cfg.m_preamp_with_rg = (float)std::clamp(c.number("preampWithRg"), -24.0, 24.0);
        if (c.has("preampWithoutRg")) cfg.m_preamp_without_rg = (float)std::clamp(c.number("preampWithoutRg"), -24.0, 24.0);
        rm->set_core_settings(cfg);
        const Json r = gf_rg(cfg);
        if (subscribed("player.replayGainChanged")) emit("player.replayGainChanged", r);
        return r;
    });
    def("gf/player.dspPresets", [](const Call&) {
        Json names = Json::array();
        long long active = -1;
        if (auto m = presets(); m.is_valid()) {
            const size_t sel = m->get_selected_preset();
            for (size_t i = 0, n = m->get_preset_count(); i < n; i++) {
                pfc::string8 name;
                m->get_preset_name(i, name);
                names.push(name.c_str());
                if (i == sel) active = (long long)i;
            }
        }
        return Json::object().set("presets", names).set("active", active);
    });
    def("gf/player.setDspPreset", [](const Call& c) {
        select_preset(c);
        if (subscribed("player.dspChanged")) emit("player.dspChanged", Json::object());
        return Json();
    });
    def("gf/player.dspChain", [](const Call&) {
        dsp_chain_config_impl chain;
        dsp_config_manager::get()->get_core_settings(chain);
        Json items = Json::array();
        for (t_size i = 0; i < chain.get_count(); i++) {
            const GUID g = chain.get_item(i).get_owner();
            pfc::string8 name;
            if (!dsp_entry::g_name_from_guid(name, g)) name = guid_string(g).c_str();
            items.push(Json::object().set("name", name.c_str()).set("guid", guid_string(g)));
        }
        return Json::object().set("items", items);
    });
    def("gf/player.advanced", [](const Call&) {
        Json items = Json::array();
        for (auto e : advconfig_entry::enumerate()) gf_adv_flat(e, items);
        return Json::object().set("root", guid_string(advconfig_entry::guid_root)).set("items", items);
    });
    def("gf/player.setAdvanced", [](const Call& c) {
        auto e = find_adv(c.required("guid"));
        const Json& v = c["value"];
        advconfig_entry_checkbox::ptr cb;
        advconfig_entry_string::ptr s;
        if (e->cast(cb)) cb->set_state(v.is_bool() ? v.as_bool() : v.as_number() != 0);
        else if (e->cast(s)) s->set_state(c.str("value").c_str());
        else fail("INVALID_PARAMS", "the entry holds no value");
        return Json::object().set("value", adv_value(e));
    });
    def("gf/player.resetAdvanced", [](const Call& c) {
        auto e = find_adv(c.required("guid"));
        e->reset();
        return Json::object().set("value", adv_value(e));
    });
    def("gf/player.follow", [](const Call&) { return gf_follow(); });
    def("gf/player.setFollow", [](const Call& c) {
        if (c.has("playbackFollowsCursor")) config_object::g_set_data_bool(standard_config_objects::bool_playback_follows_cursor, c.flag("playbackFollowsCursor"));
        if (c.has("cursorFollowsPlayback")) config_object::g_set_data_bool(standard_config_objects::bool_cursor_follows_playback, c.flag("cursorFollowsPlayback"));
        return gf_follow();
    });
    def("gf/host.components", [](const Call&) {
        Json out = Json::array();
        for (auto cv : componentversion::enumerate()) {
            pfc::string8 name, ver, file;
            cv->get_component_name(name);
            cv->get_component_version(ver);
            cv->get_file_name(file);
            out.push(Json::object().set("name", name.c_str()).set("version", ver.c_str()).set("file", file.c_str()));
        }
        return Json::object().set("components", out);
    });
    def("gf/misc.exit", [](const Call&) {
        post([] { standard_commands::main_exit(); });
        return Json();
    });
    def("gf/host.restart", [](const Call&) {
        post([] {
            if (!standard_commands::main_restart()) log::warn("web", "foobar2000 couldn't restart itself");
        });
        return Json::object().set("restarting", true);
    });
    def("gf/host.importOld", [](const Call&) { return Json::object().set("found", false); });
    def("gf/input.playerShortcut", [](const Call& c) {
        const long long key = c.integer("key");
        if (key < 1 || key > 254) fail("INVALID_PARAMS", "key must be a virtual key code");
        const bool mac = platform_name() == "macos";
        const bool ctrl = c.flag("ctrl") || (mac && c.flag("win"));
        const unsigned code = shortcut_code((unsigned)key, ctrl, c.flag("alt"), c.flag("shift"), !mac && c.flag("win"));
#ifdef FOOBAR2000_HAVE_KEYBOARD_SHORTCUTS
        return Json::object().set("handled", keyboard_shortcut_manager_v2::get()->process_keydown_simple(code));
#else
        (void)code;
        return Json::object().set("handled", false);
#endif
    });
    def("gf/host.log", [](const Call& c) {
        if (c.str("level") == "error" || c.str("level") == "warn") log_page(c.window(), "error", c.str("message"));
        return Json();
    });
    def_async("gf/tags.replayGain", [](const Call& c, Reply reply) {
        const metadb_handle_list l = gf_handles(c.array("tracks"));
        background(
            [l] {
                Json items = Json::array();
                for (t_size i = 0; i < l.get_count(); i++) {
                    metadb_info_container::ptr ic;
                    Json r = Json::object();
                    if (l[i]->get_info_ref(ic)) {
                        const replaygain_info rg = ic->info().get_replaygain();
                        if (rg.is_track_gain_present()) r.set("trackGain", (double)rg.m_track_gain);
                        if (rg.is_album_gain_present()) r.set("albumGain", (double)rg.m_album_gain);
                        if (rg.is_track_peak_present()) r.set("trackPeak", (double)rg.m_track_peak);
                        if (rg.is_album_peak_present()) r.set("albumPeak", (double)rg.m_album_peak);
                    }
                    items.push(r);
                }
                return Json::object().set("items", items);
            },
            reply);
    });
    def("gf/component.update", [](const Call&) -> Json { fail("UNSUPPORTED", "JS Panel is updated from foobar2000's components page"); });
}

}
