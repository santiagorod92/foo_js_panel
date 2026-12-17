#include "web/host.h"

#include <algorithm>
#include <cstdlib>

namespace jsp::web {

namespace {

Json info_json(t_size i) {
    auto pm = playlist_manager::get();
    pfc::string8 name;
    pm->playlist_get_name(i, name);
    bool autoPl = false;
    try {
        autoPl = autoplaylist_manager::get()->is_client_present(i);
    } catch (...) {
    }
    return Json::object()
        .set("index", num(i))
        .set("guid", playlist_guid(i))
        .set("name", name.c_str())
        .set("trackCount", num(pm->playlist_get_item_count(i)))
        .set("isActive", pm->get_active_playlist() == i)
        .set("isPlaying", pm->get_playing_playlist() == i)
        .set("isLocked", pm->playlist_lock_is_present(i))
        .set("isAutoplaylist", autoPl);
}

Json found_json(t_size i) {
    auto pm = playlist_manager::get();
    if (i == pfc_infinite || i >= pm->get_playlist_count()) return Json::object().set("found", false);
    pfc::string8 name;
    pm->playlist_get_name(i, name);
    metadb_handle_list items;
    pm->playlist_get_all_items(i, items);
    return Json::object()
        .set("found", true)
        .set("index", num(i))
        .set("guid", playlist_guid(i))
        .set("name", name.c_str())
        .set("trackCount", num(pm->playlist_get_item_count(i)))
        .set("isActive", pm->get_active_playlist() == i)
        .set("isPlaying", pm->get_playing_playlist() == i)
        .set("isLocked", pm->playlist_lock_is_present(i))
        .set("duration", num(items.calc_total_duration()));
}

std::string tf_value(const metadb_handle_ptr& h, const char* pattern) {
    std::string v = eval_tf(h, compile_tf(pattern));
    return v == "?" ? std::string() : v;
}

Json row_json(const metadb_handle_ptr& h, t_size index, const Fields& fields, const Json& formats) {
    Json r = track_json(h, fields);
    r.set("index", num(index));
    if (wants(fields, "composer")) r.set("composer", tf_value(h, "[%composer%]"));
    if (wants(fields, "comment")) r.set("comment", tf_value(h, "[%comment%]"));
    if (wants(fields, "playCount")) {
        const std::string pc = tf_value(h, "[%play_count%]");
        if (!pc.empty()) r.set("playCount", std::atoll(pc.c_str()));
    }
    const std::pair<const char*, const char*> dates[] = { { "firstPlayed", "[%first_played%]" }, { "lastPlayed", "[%last_played%]" }, { "added", "[%added%]" } };
    for (const auto& [key, tf] : dates)
        if (wants(fields, key)) {
            const std::string v = tf_value(h, tf);
            if (!v.empty() && v != "N/A") r.set(key, v);
        }
    if (formats.is_object() && !formats.keys().empty()) {
        Json f = Json::object();
        for (const auto& k : formats.keys())
            if (formats[k].is_string()) f.set(k, eval_tf(h, compile_tf(formats[k].as_string())));
        r.set("formats", f);
    }
    return r;
}

Json add_result(t_size pl, t_size requested, t_size added, t_size before, const char* countKey) {
    return Json::object()
        .set("playlist", num(pl))
        .set("playlistGuid", playlist_guid(pl))
        .set(countKey, num(requested))
        .set("addedCount", num(added))
        .set("invalidCount", num(requested > added ? requested - added : 0))
        .set("countBefore", num(before))
        .set("totalCount", num(playlist_manager::get()->playlist_get_item_count(pl)));
}

struct Inserted {
    t_size playlist = pfc_infinite, before = 0, added = 0;
};

Inserted insert_into(const std::string& guid, metadb_handle_list_cref items) {
    auto pm = playlist_manager::get();
    Inserted r;
    r.playlist = find_playlist(guid);
    if (r.playlist == pfc_infinite) return r;
    r.before = pm->playlist_get_item_count(r.playlist);
    pm->playlist_undo_backup(r.playlist);
    pm->playlist_add_items(r.playlist, items, pfc::bit_array_false());
    r.added = pm->playlist_get_item_count(r.playlist) - r.before;
    return r;
}

std::vector<t_size> index_list(const Json& a) {
    std::vector<t_size> out;
    for (const Json& v : a.items())
        if (v.is_number() && v.as_number() >= 0) out.push_back((t_size)v.as_number());
    return out;
}

std::vector<t_size> permutation(const std::vector<t_size>& order, t_size n, const char* what) {
    if (order.size() != n) fail("INVALID_PARAMS", what);
    std::vector<bool> seen(n);
    for (t_size v : order) {
        if (v >= n || seen[v]) fail("INVALID_PARAMS", what);
        seen[v] = true;
    }
    return order;
}

int g_opSeq = 0;

class PlaylistEvents : public playlist_callback_static {
public:
    unsigned get_flags() override {
        return flag_on_items_added | flag_on_items_reordered | flag_on_items_removed | flag_on_items_replaced | flag_on_playlist_activate |
               flag_on_playlist_created | flag_on_playlists_reorder | flag_on_playlists_removed | flag_on_playlist_renamed | flag_on_playlists_removing;
    }
    void on_items_added(t_size pl, t_size start, metadb_handle_list_cref items, const bit_array&) override {
        if (!active()) return;
        bump_content_version(pl);
        emit("playlist:itemsAdded", base(pl).set("start", num(start)).set("count", num(items.get_count())).set("contentVersion", content_version(pl)));
    }
    void on_items_reordered(t_size pl, const t_size*, t_size count) override {
        if (!active()) return;
        bump_content_version(pl);
        emit("playlist:itemsReordered", base(pl).set("count", num(count)).set("contentVersion", content_version(pl)));
    }
    void on_items_removing(t_size, const bit_array&, t_size, t_size) override {}
    void on_items_removed(t_size pl, const bit_array&, t_size oldCount, t_size newCount) override {
        if (!active()) return;
        bump_content_version(pl);
        emit("playlist:itemsRemoved", base(pl).set("oldCount", num(oldCount)).set("newCount", num(newCount)).set("contentVersion", content_version(pl)));
    }
    void on_items_selection_change(t_size, const bit_array&, const bit_array&) override {}
    void on_item_focus_change(t_size, t_size, t_size) override {}
    void on_items_modified(t_size, const bit_array&) override {}
    void on_items_modified_fromplayback(t_size, const bit_array&, play_control::t_display_level) override {}
    void on_items_replaced(t_size pl, const bit_array&, const pfc::list_base_const_t<t_on_items_replaced_entry>& data) override {
        if (!active()) return;
        bump_content_version(pl);
        emit("playlist:itemsReplaced", base(pl).set("count", num(data.get_count())).set("contentVersion", content_version(pl)));
    }
    void on_item_ensure_visible(t_size, t_size) override {}
    void on_playlist_activate(t_size oldIdx, t_size newIdx) override {
        if (!active()) return;
        emit("playlist:activated", Json::object()
                                       .set("oldIndex", oldIdx == pfc_infinite ? -1LL : (long long)oldIdx)
                                       .set("newIndex", newIdx == pfc_infinite ? -1LL : (long long)newIdx)
                                       .set("newGuid", newIdx == pfc_infinite ? Json() : Json(playlist_guid(newIdx))));
    }
    void on_playlist_created(t_size idx, const char* name, t_size len) override {
        if (active()) emit("playlist:created", Json::object().set("index", num(idx)).set("guid", playlist_guid(idx)).set("name", std::string(name, len)));
    }
    void on_playlists_reorder(const t_size*, t_size count) override {
        if (!active()) return;
        Json guids = Json::array();
        for (t_size i = 0, n = playlist_manager::get()->get_playlist_count(); i < n; i++) guids.push(playlist_guid(i));
        emit("playlist:reordered", Json::object().set("count", num(count)).set("guids", guids));
    }
    void on_playlists_removing(const bit_array& mask, t_size oldCount, t_size) override {
        m_indices = Json::array();
        m_guids = Json::array();
        if (!active()) return;
        for (t_size i = 0; i < oldCount; i++)
            if (mask[i]) {
                m_indices.push(num(i));
                m_guids.push(playlist_guid(i));
            }
    }
    void on_playlists_removed(const bit_array&, t_size oldCount, t_size newCount) override {
        if (active())
            emit("playlist:removed", Json::object().set("oldCount", num(oldCount)).set("newCount", num(newCount)).set("indices", m_indices).set("guids", m_guids));
        m_indices = Json::array();
        m_guids = Json::array();
    }
    void on_playlist_renamed(t_size idx, const char* name, t_size len) override {
        if (active()) emit("playlist:renamed", Json::object().set("index", num(idx)).set("guid", playlist_guid(idx)).set("name", std::string(name, len)));
    }
    void on_default_format_changed() override {}
    void on_playback_order_changed(t_size) override {}
    void on_playlist_locked(t_size, bool) override {}

private:
    static Json base(t_size pl) { return Json::object().set("playlist", num(pl)).set("playlistGuid", playlist_guid(pl)); }
    Json m_indices = Json::array(), m_guids = Json::array();
};
FB2K_SERVICE_FACTORY(PlaylistEvents);

AsyncHandler add_paths(const char* countKey, bool order) {
    return [countKey, order](const Call& c, Reply reply) {
        const PlaylistRef r = resolve_playlist(c);
        check_unlocked(r.index, playlist_lock::filter_add);
        const Json paths = c.array("paths");
        const std::string guid = r.guid;
        add_locations(paths, [=](metadb_handle_list_cref items) {
            const Inserted in = insert_into(guid, items);
            if (in.playlist == pfc_infinite) return reply(error_envelope("NOT_FOUND", "the playlist was removed"));
            if (!order) return reply(add_result(in.playlist, paths.items().size(), in.added, in.before, countKey));
            Json o = Json::array();
            for (t_size i = 0; i < in.added; i++) o.push(num(in.before + i));
            reply(Json::object().set("playlist", num(in.playlist)).set("playlistGuid", playlist_guid(in.playlist)).set("addedCount", num(in.added)).set("order", o));
        });
    };
}

}

JSP_WEB_API(register_playlist) {
    def("playlist.getAll", [](const Call&) {
        Json a = Json::array();
        const t_size n = playlist_manager::get()->get_playlist_count();
        for (t_size i = 0; i < n; i++) a.push(info_json(i));
        return Json::object().set("playlists", a).set("count", num(n));
    });
    def("playlist.getActive", [](const Call&) { return found_json(playlist_manager::get()->get_active_playlist()); });
    def("playlist.getPlaying", [](const Call&) { return found_json(playlist_manager::get()->get_playing_playlist()); });
    def("playlist.setActive", [](const Call& c) {
        playlist_manager::get()->set_active_playlist(resolve_playlist(c, false).index);
        return Json();
    });
    def("playlist.create", [](const Call& c) {
        auto pm = playlist_manager::get();
        const std::string name = c.str("name");
        const t_size pos = c.has("position") ? (t_size)std::max(0LL, c.integer("position")) : pfc_infinite;
        const std::string n = name.empty() ? "New Playlist" : name;
        const t_size idx = pm->create_playlist(n.c_str(), pfc_infinite, pos);
        if (idx == pfc_infinite) fail("OPERATION_FAILED", "the playlist cannot be created");
        return Json::object().set("index", num(idx)).set("guid", playlist_guid(idx));
    });
    def("playlist.remove", [](const Call& c) {
        if (!playlist_manager::get()->remove_playlist(resolve_playlist(c, false).index)) fail("OPERATION_FAILED", "the playlist cannot be removed");
        return Json();
    });
    def("playlist.rename", [](const Call& c) {
        const PlaylistRef r = resolve_playlist(c, false);
        const std::string n = c.required("name");
        if (!playlist_manager::get()->playlist_rename(r.index, n.c_str(), n.size())) fail("LOCKED", "the playlist cannot be renamed");
        return Json();
    });
    def("playlist.clear", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_unlocked(r.index, playlist_lock::filter_remove);
        const t_size before = pm->playlist_get_item_count(r.index);
        pm->playlist_undo_backup(r.index);
        pm->playlist_clear(r.index);
        const t_size after = pm->playlist_get_item_count(r.index);
        return Json::object().set("playlist", num(r.index)).set("playlistGuid", r.guid).set("clearedCount", num(before - after)).set("remainingCount", num(after));
    });
    def("playlist.duplicate", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        pfc::string8 src;
        pm->playlist_get_name(r.index, src);
        const std::string name = c.str("name");
        const std::string n = name.empty() ? std::string(src.c_str()) + " (copy)" : name;
        metadb_handle_list items;
        pm->playlist_get_all_items(r.index, items);
        const t_size idx = pm->create_playlist(n.c_str(), pfc_infinite, r.index + 1);
        pm->playlist_add_items(idx, items, pfc::bit_array_false());
        return Json::object()
            .set("index", num(idx))
            .set("sourcePlaylist", num(r.index))
            .set("sourcePlaylistGuid", r.guid)
            .set("newPlaylist", num(idx))
            .set("guid", playlist_guid(idx))
            .set("name", n)
            .set("trackCount", num(items.get_count()));
    });
    def("playlist.reorderPlaylists", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size n = pm->get_playlist_count();
        std::vector<t_size> order;
        const Json& guids = c.array("newOrderGuids");
        if (!guids.items().empty())
            for (const Json& g : guids.items()) order.push_back(find_playlist(g.as_string()));
        else order = index_list(c.array("newOrder"));
        order = permutation(order, n, "the order must name every playlist once");
        if (!pm->reorder(order.data(), n)) fail("OPERATION_FAILED", "the playlists cannot be reordered");
        return Json::object().set("count", num(n));
    });
    def("playlist.createAutoplaylist", [](const Call& c) {
        auto pm = playlist_manager::get();
        const std::string query = c.required("query");
        const std::string name = c.str("name");
        const std::string n = name.empty() ? query : name;
        const t_size idx = pm->create_playlist(n.c_str(), pfc_infinite, pfc_infinite);
        try {
            const t_uint32 flags = c.flag("keepSorted") ? autoplaylist_flag_sort : 0;
            autoplaylist_manager::get()->add_client_simple(query.c_str(), c.str("sort").c_str(), idx, flags);
        } catch (const std::exception& e) {
            pm->remove_playlist(idx);
            fail("INVALID_PARAMS", e.what());
        }
        return Json::object().set("index", num(idx)).set("playlist", num(idx)).set("guid", playlist_guid(idx)).set("name", n).set("query", query);
    });
    def("playlist.reorder", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_version(c, r.index);
        check_unlocked(r.index, playlist_lock::filter_reorder);
        const t_size n = pm->playlist_get_item_count(r.index);
        const std::vector<t_size> order = permutation(index_list(c.array("newOrder")), n, "newOrder must list every row once");
        pm->playlist_undo_backup(r.index);
        pm->playlist_reorder_items(r.index, order.data(), n);
        return Json::object().set("playlist", num(r.index)).set("playlistGuid", r.guid).set("itemCount", num(n)).set("contentVersion", content_version(r.index));
    });
    def("playlist.getTrackCount", [](const Call& c) { return Json::object().set("count", num(playlist_manager::get()->playlist_get_item_count(resolve_playlist(c).index))); });
    def("playlist.setSelection", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_version(c, r.index);
        const t_size n = pm->playlist_get_item_count(r.index);
        pfc::bit_array_bittable sel(n);
        for (t_size v : index_list(c.array("indices")))
            if (v < n) sel.set(v, true);
        if (c.flag("clearOthers", true)) pm->playlist_set_selection(r.index, pfc::bit_array_true(), sel);
        else pm->playlist_set_selection(r.index, sel, pfc::bit_array_true());
        return Json::object().set("contentVersion", content_version(r.index));
    });
    def("playlist.removeTracks", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_version(c, r.index);
        check_unlocked(r.index, playlist_lock::filter_remove);
        const t_size n = pm->playlist_get_item_count(r.index);
        pfc::bit_array_bittable mask(n);
        for (t_size v : index_list(c.array("items")))
            if (v < n) mask.set(v, true);
        pm->playlist_undo_backup(r.index);
        pm->playlist_remove_items(r.index, mask);
        return Json::object().set("contentVersion", content_version(r.index));
    });
    def("playlist.playTrack", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_version(c, r.index);
        const t_size idx = c.has("index") ? (t_size)c.integer("index", -1) : pm->playlist_get_focus_item(r.index);
        if (idx >= pm->playlist_get_item_count(r.index)) fail("INVALID_INDEX", "no row at that index");
        pm->set_active_playlist(r.index);
        pm->playlist_set_focus_item(r.index, idx);
        pm->playlist_execute_default_action(r.index, idx);
        return Json();
    });
    def("playlist.focusTrack", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_version(c, r.index);
        const t_size idx = (t_size)c.integer("index", -1);
        if (idx >= pm->playlist_get_item_count(r.index)) fail("INVALID_INDEX", "no row at that index");
        pm->playlist_set_focus_item(r.index, idx);
        pm->playlist_ensure_visible(r.index, idx);
        return Json();
    });
    def_async("playlist.addPaths", add_paths("requestedPaths", false));
    def_async("playlist.addPathsSequential", add_paths("requestedPaths", true));
    def("playlist.addHandles", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_unlocked(r.index, playlist_lock::filter_add);
        const Json& hs = c.array("handles");
        const metadb_handle_list l = handles_from(hs);
        const t_size before = pm->playlist_get_item_count(r.index);
        pm->playlist_undo_backup(r.index);
        pm->playlist_add_items(r.index, l, pfc::bit_array_false());
        return add_result(r.index, hs.items().size(), pm->playlist_get_item_count(r.index) - before, before, "requestedCount");
    });
    def("playlist.addPathsAsync", [](const Call& c) {
        const PlaylistRef r = resolve_playlist(c);
        check_unlocked(r.index, playlist_lock::filter_add);
        const Json paths = c.array("paths");
        const std::string op = "add-" + std::to_string(++g_opSeq);
        const std::string guid = r.guid;
        const t_size total = paths.items().size();
        add_locations(paths, [=](metadb_handle_list_cref items) {
            const Inserted in = insert_into(guid, items);
            Json d = Json::object().set("operationId", op).set("playlistGuid", guid).set("addedCount", num(in.added)).set("totalCount", num(total));
            if (in.playlist == pfc_infinite) d.set("success", false).set("status", "failed").set("reason", "targetRemoved");
            else d.set("success", in.added > 0 || total == 0).set("status", in.added == 0 && total ? "failed" : "completed");
            emit("playlist:addComplete", d);
        });
        return Json::object().set("operationId", op).set("playlistGuid", guid).set("status", "pending").set("totalCount", num(total)).set("invalidCount", 0);
    });
    def("playlist.getTracks", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        const t_size total = pm->playlist_get_item_count(r.index);
        const t_size start = (t_size)std::max(0LL, c.integer("start"));
        const t_size count = c.has("count") ? (t_size)std::max(0LL, c.integer("count")) : total;
        const t_size end = std::min(total, start + std::min(count, total));
        const Fields fields = fields_param(c);
        const Json& formats = c.object("formats");
        Json rows = Json::array();
        for (t_size i = start; i < end; i++) {
            metadb_handle_ptr h;
            if (pm->playlist_get_item_handle(h, r.index, i)) rows.push(row_json(h, i, fields, formats));
        }
        return Json::object()
            .set("playlist", num(r.index))
            .set("playlistGuid", r.guid)
            .set("start", num(start))
            .set("count", num(rows.items().size()))
            .set("total", num(total))
            .set("tracks", rows)
            .set("contentVersion", content_version(r.index));
    });
    def("playlist.getGroupRuns", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        const Json& patterns = c.array("patterns");
        const auto& pats = patterns.items();
        if (pats.empty() || pats.size() > 2) fail("INVALID_PARAMS", "one or two patterns");
        const auto tf1 = compile_tf(pats[0].as_string());
        const titleformat_object::ptr tf2 = pats.size() > 1 ? compile_tf(pats[1].as_string()) : titleformat_object::ptr();
        metadb_handle_list items;
        pm->playlist_get_all_items(r.index, items);
        struct Run {
            t_size start = 0, count = 0;
            std::string key;
            std::vector<Run> sub;
        };
        std::vector<Run> runs;
        for (t_size i = 0; i < items.get_count(); i++) {
            const std::string k = eval_tf(items[i], tf1);
            if (runs.empty() || runs.back().key != k) runs.push_back({ i, 0, k, {} });
            Run& run = runs.back();
            run.count++;
            if (tf2.is_valid()) {
                const std::string k2 = eval_tf(items[i], tf2);
                if (run.sub.empty() || run.sub.back().key != k2) run.sub.push_back({ i, 0, k2, {} });
                run.sub.back().count++;
            }
        }
        Json out = Json::array();
        for (const Run& run : runs) {
            Json j = Json::object().set("start", num(run.start)).set("count", num(run.count)).set("key", run.key);
            if (tf2.is_valid()) {
                Json sub = Json::array();
                for (const Run& s : run.sub) sub.push(Json::object().set("start", num(s.start)).set("count", num(s.count)).set("key", s.key));
                j.set("sub", sub);
            }
            out.push(j);
        }
        return Json::object()
            .set("playlist", num(r.index))
            .set("playlistGuid", r.guid)
            .set("total", num(items.get_count()))
            .set("runs", out)
            .set("contentVersion", content_version(r.index));
    });
    def("playlist.insertTracks", [](const Call& c) {
        auto pm = playlist_manager::get();
        const PlaylistRef r = resolve_playlist(c);
        check_version(c, r.index);
        check_unlocked(r.index, playlist_lock::filter_add);
        const Json& hs = c.array("handles");
        const metadb_handle_list l = handles_from(hs);
        const t_size before = pm->playlist_get_item_count(r.index);
        const long long pos = std::clamp(c.has("position") ? c.integer("position") : (long long)before, 0LL, (long long)before);
        pm->playlist_undo_backup(r.index);
        pm->playlist_insert_items(r.index, (t_size)pos, l, pfc::bit_array_false());
        const t_size after = pm->playlist_get_item_count(r.index);
        return Json::object()
            .set("playlist", num(r.index))
            .set("playlistGuid", r.guid)
            .set("insertIndex", pos)
            .set("requestedCount", num(hs.items().size()))
            .set("addedCount", num(after - before))
            .set("invalidCount", num(hs.items().size() - l.get_count()))
            .set("countBefore", num(before))
            .set("totalCount", num(after))
            .set("contentVersion", content_version(r.index));
    });
    def("playlist.undo", [](const Call& c) {
        if (!playlist_manager::get()->playlist_undo_restore(resolve_playlist(c).index)) fail("NOT_FOUND", "nothing to undo");
        return Json();
    });
    def("playlist.redo", [](const Call& c) {
        if (!playlist_manager::get()->playlist_redo_restore(resolve_playlist(c).index)) fail("NOT_FOUND", "nothing to redo");
        return Json();
    });
}


namespace {

t_size gf_playlist(const Call& c) {
    const std::string g = c.str("playlist");
    const t_size i = g.empty() ? playlist_manager::get()->get_active_playlist() : find_playlist(g);
    if (i == pfc_infinite) fail("NOT_FOUND", "no such playlist");
    return i;
}

bool file_present(const metadb_handle_ptr& h) {
    try {
        return filesystem::g_exists(h->get_path(), fb2k::noAbort);
    } catch (...) {
        return true;
    }
}

Json gf_added(t_size pl, t_size first, t_size added) {
    return Json::object().set("added", num(added)).set("first", num(first)).set("total", num(playlist_manager::get()->playlist_get_item_count(pl)));
}

void gf_changed(const char* what, t_size pl, bool withCount = true) {
    if (!subscribed("playlist.changed")) return;
    Json d = Json::object().set("what", what);
    if (pl != pfc_infinite && pl < playlist_manager::get()->get_playlist_count()) {
        d.set("playlist", playlist_guid(pl));
        if (withCount) d.set("count", num(playlist_manager::get()->playlist_get_item_count(pl)));
    }
    emit("playlist.changed", d);
}

class GfPlaylistEvents : public playlist_callback_static {
public:
    unsigned get_flags() override {
        return flag_on_items_added | flag_on_items_reordered | flag_on_items_removed | flag_on_items_replaced | flag_on_items_modified | flag_on_playlist_activate |
               flag_on_playlist_created | flag_on_playlists_reorder | flag_on_playlists_removed | flag_on_playlist_renamed;
    }
    void on_items_added(t_size pl, t_size, metadb_handle_list_cref, const bit_array&) override { gf_changed("added", pl); }
    void on_items_reordered(t_size pl, const t_size*, t_size) override { gf_changed("reordered", pl); }
    void on_items_removing(t_size, const bit_array&, t_size, t_size) override {}
    void on_items_removed(t_size pl, const bit_array&, t_size, t_size) override { gf_changed("removed", pl); }
    void on_items_selection_change(t_size, const bit_array&, const bit_array&) override {}
    void on_item_focus_change(t_size, t_size, t_size) override {}
    void on_items_modified(t_size pl, const bit_array&) override { gf_changed("modified", pl); }
    void on_items_modified_fromplayback(t_size, const bit_array&, play_control::t_display_level) override {}
    void on_items_replaced(t_size pl, const bit_array&, const pfc::list_base_const_t<t_on_items_replaced_entry>&) override { gf_changed("modified", pl); }
    void on_item_ensure_visible(t_size, t_size) override {}
    void on_playlist_activate(t_size, t_size newIdx) override { gf_changed("active", newIdx, false); }
    void on_playlist_created(t_size idx, const char*, t_size) override { gf_changed("list", idx, false); }
    void on_playlists_reorder(const t_size*, t_size) override { gf_changed("list", pfc_infinite); }
    void on_playlists_removing(const bit_array&, t_size, t_size) override {}
    void on_playlists_removed(const bit_array&, t_size, t_size) override { gf_changed("list", pfc_infinite); }
    void on_playlist_renamed(t_size idx, const char*, t_size) override { gf_changed("list", idx, false); }
    void on_default_format_changed() override {}
    void on_playback_order_changed(t_size) override {}
    void on_playlist_locked(t_size, bool) override {}
};
FB2K_SERVICE_FACTORY(GfPlaylistEvents);

}

JSP_WEB_API(register_gf_playlist) {
    def("gf/playlist.list", [](const Call&) {
        Json a = Json::array();
        for (t_size i = 0, n = playlist_manager::get()->get_playlist_count(); i < n; i++) a.push(info_json(i));
        return Json::object().set("playlists", a);
    });
    def("gf/playlist.getTracks", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        const t_size total = pm->playlist_get_item_count(pl);
        const t_size start = (t_size)std::max(0LL, c.integer("start"));
        const t_size end = std::min(total, start + (t_size)std::clamp(c.integer("count", 200), 1LL, 100000LL));
        Json tracks = Json::array();
        for (t_size i = start; i < end; i++) {
            metadb_handle_ptr h;
            if (pm->playlist_get_item_handle(h, pl, i)) tracks.push(gf_track(h));
        }
        return Json::object().set("tracks", tracks).set("total", num(total));
    });
    def("gf/playlist.play", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        const t_size idx = (t_size)std::max(0LL, c.integer("index"));
        if (idx >= pm->playlist_get_item_count(pl)) fail("NOT_FOUND", "no row at that index");
        pm->set_active_playlist(pl);
        pm->playlist_set_focus_item(pl, idx);
        pm->playlist_execute_default_action(pl, idx);
        return Json();
    });
    def("gf/playlist.setActive", [](const Call& c) {
        playlist_manager::get()->set_active_playlist(gf_playlist(c));
        return Json();
    });
    def("gf/playlist.create", [](const Call& c) {
        const std::string name = c.str("name").empty() ? "New Playlist" : c.str("name");
        const t_size idx = playlist_manager::get()->create_playlist(name.c_str(), pfc_infinite, c.has("index") ? (t_size)std::max(0LL, c.integer("index")) : pfc_infinite);
        if (idx == pfc_infinite) fail("OPERATION_FAILED", "the playlist cannot be created");
        return Json::object().set("guid", playlist_guid(idx));
    });
    def("gf/playlist.rename", [](const Call& c) {
        const std::string n = c.required("name");
        if (!playlist_manager::get()->playlist_rename(gf_playlist(c), n.c_str(), n.size())) fail("LOCKED", "the playlist cannot be renamed");
        return Json();
    });
    def("gf/playlist.remove", [](const Call& c) {
        if (!playlist_manager::get()->remove_playlist(gf_playlist(c))) fail("OPERATION_FAILED", "the playlist cannot be removed");
        return Json();
    });
    def("gf/playlist.addTracks", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_add);
        const metadb_handle_list l = gf_handles(c.array("tracks"));
        const t_size before = pm->playlist_get_item_count(pl);
        const t_size at = c.has("at") ? std::min(before, (t_size)std::max(0LL, c.integer("at"))) : before;
        pm->playlist_undo_backup(pl);
        pm->playlist_insert_items(pl, at, l, pfc::bit_array_false());
        return gf_added(pl, at, pm->playlist_get_item_count(pl) - before);
    });
    def_async("gf/playlist.addPaths", [](const Call& c, Reply reply) {
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_add);
        const std::string guid = playlist_guid(pl);
        const long long at = c.has("at") ? c.integer("at") : -1;
        add_locations(c.array("paths"), [guid, at, reply](metadb_handle_list_cref items) {
            auto pm = playlist_manager::get();
            const t_size p = find_playlist(guid);
            if (p == pfc_infinite) return reply(error_envelope("NOT_FOUND", "the playlist was removed"));
            const t_size before = pm->playlist_get_item_count(p);
            const t_size where = at >= 0 ? std::min(before, (t_size)at) : before;
            pm->playlist_undo_backup(p);
            pm->playlist_insert_items(p, where, items, pfc::bit_array_false());
            reply(gf_added(p, where, pm->playlist_get_item_count(p) - before));
        });
    });
    def("gf/playlist.removeTracks", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_remove);
        const t_size n = pm->playlist_get_item_count(pl);
        pfc::bit_array_bittable mask(n);
        size_t removed = 0;
        for (t_size v : index_list(c.array("indexes")))
            if (v < n && !mask.get(v)) mask.set(v, true), removed++;
        pm->playlist_undo_backup(pl);
        pm->playlist_remove_items(pl, mask);
        return Json::object().set("removed", num(removed)).set("total", num(pm->playlist_get_item_count(pl))).set("revision", content_version(pl));
    });
    def("gf/playlist.replace", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_add | playlist_lock::filter_remove);
        const Json refs = c.array("tracks");
        const metadb_handle_list l = gf_handles(refs);
        if (l.get_count() != refs.items().size()) fail("INVALID_PARAMS", "a track reference is invalid");
        pm->playlist_undo_backup(pl);
        pm->playlist_clear(pl);
        pm->playlist_add_items(pl, l, pfc::bit_array_false());
        const t_size total = pm->playlist_get_item_count(pl);
        return Json::object().set("added", num(total)).set("total", num(total)).set("revision", content_version(pl));
    });
    def("gf/playlist.relink", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_replace);
        const bool onlyMissing = c.flag("onlyMissing");
        const t_size n = pm->playlist_get_item_count(pl);
        std::vector<std::pair<t_size, metadb_handle_ptr>> todo;
        size_t skipped = 0;
        for (const Json& f : c.array("fixes").items()) {
            const long long index = f["index"].is_number() ? (long long)f["index"].as_number() : -1;
            metadb_handle_ptr row;
            if (index < 0 || (t_size)index >= n || !pm->playlist_get_item_handle(row, pl, (t_size)index) || row != gf_handle(f["expected"]))
                fail("STALE_TARGET", "the playlist changed");
            const metadb_handle_ptr to = gf_handle(f["replacement"]);
            if (!to.is_valid()) fail("INVALID_PARAMS", "a replacement is invalid");
            if (onlyMissing && file_present(row)) skipped++;
            else todo.emplace_back((t_size)index, to);
        }
        if (!todo.empty()) {
            pm->playlist_undo_backup(pl);
            for (const auto& [index, to] : todo) pm->playlist_replace_item(pl, index, to);
        }
        return Json::object().set("replaced", num(todo.size())).set("skipped", num(skipped)).set("revision", content_version(pl));
    });
    def("gf/playlist.undo", [](const Call& c) {
        const t_size pl = gf_playlist(c);
        if (c.has("revision") && c.str("revision") != content_version(pl)) return Json::object().set("done", false);
        const bool done = playlist_manager::get()->playlist_undo_restore(pl);
        return Json::object().set("done", done).set("revision", content_version(pl));
    });
    def("gf/playlist.redo", [](const Call& c) {
        const t_size pl = gf_playlist(c);
        const bool done = playlist_manager::get()->playlist_redo_restore(pl);
        return Json::object().set("done", done).set("revision", content_version(pl));
    });
    def("gf/playlist.clear", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_remove);
        pm->playlist_undo_backup(pl);
        pm->playlist_clear(pl);
        return Json();
    });
    def("gf/playlist.duplicate", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        pfc::string8 src;
        pm->playlist_get_name(pl, src);
        const std::string n = c.str("name").empty() ? std::string(src.c_str()) + " (copy)" : c.str("name");
        metadb_handle_list items;
        pm->playlist_get_all_items(pl, items);
        const t_size idx = pm->create_playlist(n.c_str(), pfc_infinite, pl + 1);
        pm->playlist_add_items(idx, items, pfc::bit_array_false());
        return Json::object().set("guid", playlist_guid(idx));
    });
    def("gf/playlist.reorder", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        check_unlocked(pl, playlist_lock::filter_reorder);
        const t_size n = pm->playlist_get_item_count(pl);
        const std::vector<t_size> order = permutation(index_list(c.array("order")), n, "order must list every row once");
        pm->playlist_undo_backup(pl);
        pm->playlist_reorder_items(pl, order.data(), n);
        return Json();
    });
    def("gf/playlist.move", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size n = pm->get_playlist_count();
        std::vector<t_size> order;
        for (const Json& g : c.array("playlists").items()) order.push_back(find_playlist(g.as_string()));
        order = permutation(order, n, "the order must name every playlist once");
        if (!pm->reorder(order.data(), n)) fail("OPERATION_FAILED", "the playlists cannot be reordered");
        return Json();
    });
    def("gf/playlist.setSelection", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        const t_size n = pm->playlist_get_item_count(pl);
        pfc::bit_array_bittable sel(n);
        for (t_size v : index_list(c.array("indexes")))
            if (v < n) sel.set(v, true);
        pm->playlist_set_selection(pl, pfc::bit_array_true(), sel);
        return Json();
    });
    def("gf/playlist.setFocus", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        const t_size idx = (t_size)std::max(0LL, c.integer("index"));
        if (idx >= pm->playlist_get_item_count(pl)) fail("NOT_FOUND", "no row at that index");
        pm->playlist_set_focus_item(pl, idx);
        pm->playlist_ensure_visible(pl, idx);
        return Json();
    });
    def("gf/playlist.createAuto", [](const Call& c) {
        auto pm = playlist_manager::get();
        const std::string query = c.required("query");
        const std::string n = c.str("name").empty() ? query : c.str("name");
        const t_size idx = pm->create_playlist(n.c_str(), pfc_infinite, pfc_infinite);
        try {
            autoplaylist_manager::get()->add_client_simple(query.c_str(), c.str("sort").c_str(), idx, c.str("sort").empty() ? 0 : autoplaylist_flag_sort);
        } catch (const std::exception& e) {
            pm->remove_playlist(idx);
            fail("INVALID_PARAMS", e.what());
        }
        return Json::object().set("guid", playlist_guid(idx));
    });
    def("gf/playlist.groupRuns", [](const Call& c) {
        auto pm = playlist_manager::get();
        const t_size pl = gf_playlist(c);
        const auto tf = compile_tf(c.str("format", "%album%"));
        metadb_handle_list items;
        pm->playlist_get_all_items(pl, items);
        Json runs = Json::array();
        std::string key;
        t_size start = 0;
        for (t_size i = 0; i <= items.get_count(); i++) {
            const std::string k = i < items.get_count() ? eval_tf(items[i], tf) : std::string();
            if (i > 0 && (i == items.get_count() || k != key)) runs.push(Json::object().set("start", num(start)).set("count", num(i - start)).set("key", key));
            if (i == 0 || k != key) start = i, key = k;
        }
        return Json::object().set("runs", runs).set("total", num(items.get_count()));
    });
}

}
