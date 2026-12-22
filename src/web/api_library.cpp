#include "web/host.h"
#include "core/fs_util.h"
#include "core/library_changes.h"
#include "core/panel.h"
#include "core/settings.h"
#include "mcp/mcp.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <thread>
#include <cstdlib>

namespace jsp::web {

namespace {

struct Album {
    std::string name, albumArtist, artist, year, genre, label;
    double duration = 0;
    std::vector<metadb_handle_ptr> tracks;
    std::set<int> discs;
};

struct AlbumIndex {
    std::vector<Album> albums;
};

uint64_t g_generation = 0;
std::shared_ptr<AlbumIndex> g_cache;
uint64_t g_cacheGeneration = ~0ull;

metadb_handle_list all_items() {
    metadb_handle_list l;
    library_manager::get()->get_all_items(l);
    l.add_items(navidrome_library_items());
    return l;
}

void require_library() {
    if (!library_manager::get()->is_library_enabled() && !navidrome_in_library()) fail("LIBRARY_DISABLED", "the media library is not configured");
}

std::string first_of(const file_info& info, const char* a, const char* b = nullptr) {
    const char* v = info.meta_get(a, 0);
    if ((!v || !*v) && b) v = info.meta_get(b, 0);
    return v ? v : "";
}

int natural(const std::string& a, const std::string& b) { return pfc::naturalSortCompareI(a.c_str(), b.c_str()); }

std::shared_ptr<AlbumIndex> build_index(const metadb_handle_list& items) {
    auto idx = std::make_shared<AlbumIndex>();
    std::map<std::string, size_t> pos;
    for (t_size i = 0; i < items.get_count(); i++) {
        const metadb_handle_ptr& h = items[i];
        metadb_info_container::ptr ic;
        if (!h->get_info_ref(ic)) continue;
        const file_info& info = ic->info();
        const char* album = info.meta_get("album", 0);
        if (!album || !*album) continue;
        const std::string aa = first_of(info, "album artist", "artist");
        const std::string key = std::string(album) + '\x01' + aa;
        auto at = pos.find(key);
        if (at == pos.end()) {
            at = pos.emplace(key, idx->albums.size()).first;
            Album a;
            a.name = album;
            a.albumArtist = aa;
            idx->albums.push_back(std::move(a));
        }
        Album& a = idx->albums[at->second];
        a.tracks.push_back(h);
        const double len = info.get_length();
        if (len > 0) a.duration += len;
        if (a.artist.empty()) a.artist = aa.empty() ? first_of(info, "artist") : aa;
        if (a.year.empty()) a.year = first_of(info, "date");
        if (a.genre.empty()) a.genre = first_of(info, "genre");
        if (a.label.empty()) a.label = first_of(info, "publisher", "label");
        if (const char* d = info.meta_get("discnumber", 0)) a.discs.insert(std::atoi(d));
    }
    return idx;
}

int track_no(const metadb_handle_ptr& h, const char* field) {
    metadb_info_container::ptr ic;
    if (!h->get_info_ref(ic)) return 0;
    const char* v = ic->info().meta_get(field, 0);
    return v ? std::atoi(v) : 0;
}

std::vector<metadb_handle_ptr> sorted_tracks(const Album& a) {
    std::vector<std::pair<std::pair<int, int>, size_t>> keys;
    for (size_t i = 0; i < a.tracks.size(); i++) keys.push_back({ { track_no(a.tracks[i], "discnumber"), track_no(a.tracks[i], "tracknumber") }, i });
    std::stable_sort(keys.begin(), keys.end());
    std::vector<metadb_handle_ptr> out;
    for (auto& k : keys) out.push_back(a.tracks[k.second]);
    return out;
}

Json album_json(const Album& a, bool withTracks) {
    const metadb_handle_ptr& first = a.tracks.front();
    Json d = Json::object()
                 .set("name", a.name)
                 .set("artist", a.artist)
                 .set("albumArtist", a.albumArtist)
                 .set("trackCount", num(a.tracks.size()))
                 .set("discCount", num(std::max<size_t>(1, a.discs.size())))
                 .set("duration", num(a.duration))
                 .set("year", a.year)
                 .set("genre", a.genre)
                 .set("label", a.label)
                 .set("firstTrackPath", first->get_path())
                 .set("firstTrackAbsolutePath", native_path(first->get_path()));
    if (withTracks) {
        Json t = Json::array();
        for (auto& h : sorted_tracks(a))
            t.push(Json::object()
                       .set("subsong", num(h->get_subsong_index()))
                       .set("trackNumber", track_no(h, "tracknumber"))
                       .set("path", h->get_path())
                       .set("absolutePath", native_path(h->get_path())));
        d.set("tracks", t);
    }
    return d;
}

void with_index(bool useCache, std::function<void(std::shared_ptr<AlbumIndex>, bool)> fn) {
    if (useCache && g_cache && g_cacheGeneration == g_generation) return fn(g_cache, true);
    metadb_handle_list items = all_items();
    const uint64_t gen = g_generation;
    std::thread([items, gen, fn = std::move(fn)] {
        auto idx = build_index(items);
        post([idx, gen, fn] {
            if (gen == g_generation) {
                g_cache = idx;
                g_cacheGeneration = gen;
            }
            fn(idx, false);
        });
    }).detach();
}

metadb_handle_list filter(const metadb_handle_list& items, const std::string& query) {
    search_filter_v2::ptr f;
    try {
        f = search_filter_manager_v2::get()->create_ex(query.c_str(), nullptr, search_filter_manager_v2::KFlagSuppressNotify);
    } catch (const std::exception& e) {
        fail("INVALID_PARAMS", e.what());
    }
    pfc::array_t<bool> mask;
    mask.set_size(items.get_count());
    abort_callback_dummy abort;
    f->test_multi_ex(items, mask.get_ptr(), abort);
    metadb_handle_list out;
    for (t_size i = 0; i < items.get_count(); i++)
        if (mask[i]) out.add_item(items[i]);
    return out;
}

Json change_payload(metadb_handle_list_cref items) {
    const bool truncated = items.get_count() > 5000;
    Json handles = Json::array();
    if (!truncated)
        for (t_size i = 0; i < items.get_count(); i++) handles.push(handle_id(items[i]));
    return Json::object().set("count", num(items.get_count())).set("handles", handles).set("truncated", truncated).set("timestamp", (long long)now_ms());
}

class LibraryEvents : public library_callback_v2 {
public:
    void on_items_added(metadb_handle_list_cref items) override {
        g_generation++;
        if (active()) emit("library:itemsAdded", change_payload(items));
    }
    void on_items_removed(metadb_handle_list_cref items) override {
        g_generation++;
        if (active()) emit("library:itemsRemoved", change_payload(items));
    }
    void on_items_modified(metadb_handle_list_cref items) override {
        g_generation++;
        if (active()) emit("library:itemsModified", change_payload(items).set("fromHook", library_callback::is_modified_from_hook()));
    }
    void on_items_modified_v2(metadb_handle_list_cref items, metadb_io_callback_v2_data&) override { on_items_modified(items); }
    void on_library_initialized() override {
        g_generation++;
        if (active()) emit("library:initialized", Json::object().set("timestamp", (long long)now_ms()));
    }
};
library_callback_factory_t<LibraryEvents> g_libraryEvents;

class MetadbEvents : public metadb_io_callback {
public:
    void on_changed_sorted(metadb_handle_list_cref items, bool fromHook) override {
        if (!subscribed("metadb:changed")) return;
        static const Fields fields = std::set<std::string>{ "handle", "path", "subsong", "rating", "title", "artist" };
        Json tracks = Json::array();
        for (t_size i = 0; i < items.get_count() && i < 50; i++) tracks.push(track_json(items[i], fields));
        emit("metadb:changed", change_payload(items).set("tracks", tracks).set("fromHook", fromHook));
    }
};
FB2K_SERVICE_FACTORY(MetadbEvents);

Json query_rows(const metadb_handle_list& m, const Fields& fields, long long offset, long long limit) {
    Json rows = Json::array();
    const long long total = (long long)m.get_count();
    for (long long i = offset; i < total && i - offset < limit; i++) {
        Json r = track_json(m[(t_size)i], fields);
        if (wants(fields, "index")) r.set("index", i);
        rows.push(std::move(r));
    }
    return rows;
}

}

JSP_WEB_API(register_library) {
    on_navidrome_library([](metadb_handle_list_cref tracks) {
        g_generation++;
        if (active()) emit("library:itemsAdded", change_payload(tracks));
    });
    def("library.getGenres", [](const Call&) {
        require_library();
        const metadb_handle_list items = all_items();
        std::map<std::string, size_t> counts;
        for (t_size i = 0; i < items.get_count(); i++) {
            metadb_info_container::ptr ic;
            if (!items[i]->get_info_ref(ic)) continue;
            for (const auto& g : meta_all(ic->info(), "genre"))
                if (!g.empty()) counts[g]++;
        }
        std::vector<std::pair<std::string, size_t>> sorted(counts.begin(), counts.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return natural(a.first, b.first) < 0; });
        Json out = Json::array();
        for (const auto& [name, count] : sorted) out.push(Json::object().set("name", name).set("trackCount", num(count)));
        return Json::object().set("genres", out);
    });
    def("library.addToPlaylist", [](const Call& c) {
        const PlaylistRef r = resolve_playlist(c);
        auto pm = playlist_manager::get();
        check_unlocked(r.index, playlist_lock::filter_add);
        const metadb_handle_list l = handles_from(c.array("paths"));
        const t_size before = pm->playlist_get_item_count(r.index);
        pm->playlist_add_items(r.index, l, pfc::bit_array_false());
        return Json::object().set("added", num(pm->playlist_get_item_count(r.index) - before));
    });
    def("library.getRoots", [](const Call&) {
        auto lm = library_manager::get();
        const bool enabled = lm->is_library_enabled();
        const metadb_handle_list items = all_items();
        std::map<std::string, size_t> roots;
        size_t skipped = 0, indexed = 0;
        for (t_size i = 0; i < items.get_count(); i++) {
            const char* p = items[i]->get_path();
            pfc::string8 rel;
            if (std::strncmp(p, "file://", 7) != 0 || !lm->get_relative_path(items[i], rel)) {
                skipped++;
                continue;
            }
            const std::string full = native_path(p);
            const std::string r = rel.c_str();
            if (full.size() < r.size() || full.compare(full.size() - r.size(), r.size(), r) != 0) {
                skipped++;
                continue;
            }
            std::string root = full.substr(0, full.size() - r.size());
            while (root.size() > 1 && (root.back() == '/' || root.back() == '\\')) root.pop_back();
            roots[root]++;
            indexed++;
        }
        std::map<std::string, size_t> names;
        for (const auto& [r, n] : roots) names[file_name(r)]++;
        std::vector<std::string> keys;
        for (const auto& [r, n] : roots) keys.push_back(r);
        std::sort(keys.begin(), keys.end(), [](const std::string& a, const std::string& b) { return natural(a, b) < 0; });
        Json out = Json::array();
        for (const auto& r : keys)
            out.push(Json::object()
                         .set("id", r)
                         .set("displayName", names[file_name(r)] > 1 ? r : file_name(r))
                         .set("rawPath", r)
                         .set("absolutePath", r)
                         .set("trackCount", num(roots[r])));
        return Json::object()
            .set("enabled", enabled)
            .set("roots", out)
            .set("total", num(keys.size()))
            .set("indexedTracks", num(indexed))
            .set("skippedTracks", num(skipped))
            .set("fromCache", false);
    });
    def_async("library.getAlbums", [](const Call& c, Reply reply) {
        require_library();
        const std::string sort = c.str("sort", "name");
        const std::string q = c.str("query");
        const long long offset = std::max(0LL, c.integer("offset"));
        const long long limit = c.has("limit") ? std::max(0LL, c.integer("limit")) : LLONG_MAX;
        const bool withTracks = c.flag("includeTracks"), withCover = c.flag("includeCover");
        const long long coverMax = c.integer("coverMaxSize");
        with_index(c.flag("useCache", true), [=](std::shared_ptr<AlbumIndex> idx, bool fromCache) {
            std::vector<const Album*> rows;
            for (auto& a : idx->albums)
                if (q.empty() || icontains(a.name, q) || icontains(a.artist, q)) rows.push_back(&a);
            std::stable_sort(rows.begin(), rows.end(), [&](const Album* x, const Album* y) {
                if (sort == "artist") {
                    if (int r = natural(x->artist, y->artist)) return r < 0;
                } else if (sort == "year") {
                    if (int r = natural(x->year, y->year)) return r < 0;
                } else if (sort == "trackCount") {
                    if (x->tracks.size() != y->tracks.size()) return x->tracks.size() > y->tracks.size();
                }
                return natural(x->name, y->name) < 0;
            });
            const long long total = (long long)rows.size();
            const long long end = std::min(total, offset + std::min(limit, total));
            std::vector<Json> albums;
            std::vector<metadb_handle_ptr> firsts;
            for (long long i = offset; i < end; i++) {
                albums.push_back(album_json(*rows[(size_t)i], withTracks));
                firsts.push_back(rows[(size_t)i]->tracks.front());
            }
            auto finish = [=](std::vector<Json> list) {
                Json out = Json::array();
                for (auto& a : list) out.push(std::move(a));
                return Json::object()
                    .set("albums", out)
                    .set("total", total)
                    .set("offset", offset)
                    .set("limit", limit == LLONG_MAX ? total : limit)
                    .set("hasMore", end < total)
                    .set("includeCover", withCover)
                    .set("fromCache", fromCache);
            };
            if (!withCover) return reply(finish(std::move(albums)));
            background(
                [albums, firsts, coverMax, finish]() mutable {
                    abort_callback_dummy abort;
                    for (size_t i = 0; i < firsts.size(); i++) {
                        try {
                            metadb_handle_list l;
                            l.add_item(firsts[i]);
                            pfc::list_single_ref_t<GUID> ids(album_art_ids::cover_front);
                            auto data = album_art_manager_v2::get()->open(l, ids, abort)->query(album_art_ids::cover_front, abort);
                            if (!data.is_valid() || (coverMax > 0 && data->get_size() > (size_t)coverMax * 1024)) continue;
                            const std::string bytes((const char*)data->get_ptr(), data->get_size());
                            albums[i].set("coverDataUrl", "data:" + sniff_image_mime(bytes) + ";base64," + pui::mcp::base64(bytes));
                        } catch (...) {
                        }
                    }
                    return finish(std::move(albums));
                },
                reply);
        });
    });
    def_async("library.getAlbumTracks", [](const Call& c, Reply reply) {
        require_library();
        const std::string album = c.str("album"), aa = c.str("albumArtist");
        with_index(true, [=](std::shared_ptr<AlbumIndex> idx, bool) {
            for (auto& a : idx->albums) {
                if (a.name != album || a.albumArtist != aa) continue;
                Json t = Json::array();
                size_t i = 0;
                for (auto& h : sorted_tracks(a)) t.push(track_json(h).set("index", num(i++)));
                return reply(Json::object().set("album", album).set("albumArtist", aa).set("row", album_json(a, false)).set("tracks", t).set("items", t).set("total", num(i)));
            }
            reply(Json::object().set("album", album).set("albumArtist", aa).set("tracks", Json::array()).set("items", Json::array()).set("total", 0));
        });
    });
    def("library.query", [](const Call& c) {
        require_library();
        const std::string q = c.required("query");
        if (icontains(q, "SORT BY")) fail("INVALID_PARAMS", "SORT BY is not accepted; use sort");
        metadb_handle_list m = filter(all_items(), q);
        const std::string sort = c.str("sort");
        if (!sort.empty())
            if (auto tf = compile_tf(sort); tf.is_valid()) m.sort_by_format(tf, nullptr);
        const long long limit = c.has("limit") ? std::max(0LL, c.integer("limit")) : LLONG_MAX;
        return Json::object().set("tracks", query_rows(m, fields_param(c), 0, limit)).set("total", num(m.get_count()));
    });
    def("library.search", [](const Call& c) {
        require_library();
        const std::string q = c.str("query");
        const long long offset = std::max(0LL, c.integer("offset"));
        const long long limit = c.has("limit") ? std::max(0LL, c.integer("limit")) : 100;
        if (q.empty()) return Json::object().set("tracks", Json::array()).set("total", 0).set("offset", offset).set("limit", limit).set("hasMore", false);
        const metadb_handle_list m = filter(all_items(), q);
        const long long total = (long long)m.get_count();
        return Json::object()
            .set("tracks", query_rows(m, fields_param(c), offset, limit))
            .set("total", total)
            .set("offset", offset)
            .set("limit", limit)
            .set("hasMore", offset + limit < total);
    });
    def("misc.showLibrarySearch", [](const Call& c) {
        const std::string q = c.str("query");
        library_search_ui::get()->show(q.c_str());
        return Json::object().set("query", q);
    });
}


namespace {

std::string album_key(const Album& a) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)fnv1a(a.name + '\x01' + a.albumArtist));
    return buf;
}

Json gf_album(const Album& a) {
    const metadb_handle_ptr first = sorted_tracks(a).front();
    return Json::object()
        .set("key", album_key(a))
        .set("name", a.name)
        .set("albumArtist", a.albumArtist)
        .set("date", a.year)
        .set("genre", a.genre)
        .set("trackCount", num(a.tracks.size()))
        .set("duration", num(a.duration))
        .set("firstTrack", Json::object().set("path", first->get_path()).set("subsong", num(first->get_subsong_index())))
        .set("art", gf_art_url(first));
}

LibraryChanges& gf_changes() {
    static LibraryChanges changes((long long)now_ms());
    return changes;
}

void gf_changed() {
    if (subscribed("library.changed")) emit("library.changed", Json::object().set("rev", gf_changes().rev()));
}

void gf_record(LibraryChanges::Kind kind, metadb_handle_list_cref items) {
    std::vector<LibraryChanges::Ref> refs;
    refs.reserve(items.get_count());
    for (t_size i = 0; i < items.get_count(); i++) refs.emplace_back(items[i]->get_path(), items[i]->get_subsong_index());
    gf_changes().record(kind, refs);
    gf_changed();
}

Json gf_ref(const LibraryChanges::Ref& r) { return Json::object().set("path", r.first).set("subsong", num(r.second)); }

class GfLibraryEvents : public library_callback_v2 {
public:
    void on_items_added(metadb_handle_list_cref items) override { gf_record(LibraryChanges::Kind::Added, items); }
    void on_items_removed(metadb_handle_list_cref items) override { gf_record(LibraryChanges::Kind::Removed, items); }
    void on_items_modified(metadb_handle_list_cref items) override { gf_record(LibraryChanges::Kind::Modified, items); }
    void on_items_modified_v2(metadb_handle_list_cref items, metadb_io_callback_v2_data&) override { on_items_modified(items); }
    void on_library_initialized() override {
        gf_changes().reset();
        gf_changed();
        preload_navidrome_library();
    }
};
library_callback_factory_t<GfLibraryEvents> g_gfLibraryEvents;

std::string strip_slash(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    return p;
}

}

JSP_WEB_API(register_gf_library) {
    on_navidrome_library([](metadb_handle_list_cref tracks) { gf_record(LibraryChanges::Kind::Added, tracks); });
    def_async("gf/library.albums", [](const Call& c, Reply reply) {
        require_library();
        const long long limit = std::max(1LL, c.integer("limit", 100000));
        with_index(true, [limit, reply](std::shared_ptr<AlbumIndex> idx, bool) {
            Json albums = Json::array();
            long long n = 0;
            for (const Album& a : idx->albums) {
                if (n++ >= limit) break;
                albums.push(gf_album(a));
            }
            reply(Json::object().set("albums", albums).set("total", num(idx->albums.size())));
        });
    });
    def_async("gf/library.tracksOf", [](const Call& c, Reply reply) {
        require_library();
        std::set<std::string> keys;
        for (const Json& k : c.array("keys").items())
            if (k.is_string()) keys.insert(k.as_string());
        with_index(true, [keys, reply](std::shared_ptr<AlbumIndex> idx, bool) {
            Json out = Json::object();
            for (const Album& a : idx->albums) {
                const std::string key = album_key(a);
                if (!keys.count(key)) continue;
                Json tracks = Json::array();
                for (auto& h : sorted_tracks(a)) tracks.push(gf_track(h));
                out.set(key, tracks);
            }
            reply(Json::object().set("albums", out));
        });
    });
    def("gf/library.search", [](const Call& c) {
        require_library();
        metadb_handle_list m = filter(all_items(), c.required("query"));
        const std::string sort = c.str("sort");
        if (!sort.empty())
            if (auto tf = compile_tf(sort); tf.is_valid()) m.sort_by_format(tf, nullptr);
        const t_size n = m.get_count();
        const t_size offset = (t_size)std::clamp(c.integer("offset"), 0LL, (long long)n);
        const t_size limit = (t_size)std::clamp(c.integer("limit", 100000), 1LL, 1000000LL);
        const bool refs = c.str("detail") == "refs", wide = c.flag("wide"), descending = c.flag("descending");
        Json rows = Json::array();
        for (t_size i = offset; i < n && i - offset < limit; i++) {
            const metadb_handle_ptr& h = m[descending ? n - 1 - i : i];
            rows.push(refs ? gf_ref({ h->get_path(), h->get_subsong_index() }) : gf_track(h, wide));
        }
        return Json::object().set(refs ? "refs" : "tracks", rows).set("total", num(n)).set("rev", gf_changes().rev());
    });
    def("gf/library.changes", [](const Call& c) {
        const LibraryChanges::Delta d = gf_changes().since(c.integer("since", -1));
        if (d.full) return Json::object().set("rev", d.rev).set("full", true);
        const bool wide = c.flag("wide");
        auto tracks = [wide](const std::vector<LibraryChanges::Ref>& refs) {
            Json out = Json::array();
            auto db = metadb::get();
            for (const auto& r : refs) out.push(gf_track(db->handle_create(r.first.c_str(), r.second), wide));
            return out;
        };
        Json removed = Json::array();
        for (const auto& r : d.removed) removed.push(gf_ref(r));
        return Json::object().set("rev", d.rev).set("full", false).set("added", tracks(d.added)).set("modified", tracks(d.modified)).set("removed", removed);
    });
    def("gf/library.folders", [](const Call&) {
        auto lm = library_manager::get();
        const metadb_handle_list items = all_items();
        std::map<std::string, size_t> roots;
        for (t_size i = 0; i < items.get_count(); i++) {
            const char* p = items[i]->get_path();
            pfc::string8 rel;
            if (std::strncmp(p, "file://", 7) != 0 || !lm->get_relative_path(items[i], rel)) continue;
            const std::string full = native_path(p), r = rel.c_str();
            if (full.size() < r.size() || full.compare(full.size() - r.size(), r.size(), r) != 0) continue;
            roots[strip_slash(full.substr(0, full.size() - r.size()))]++;
        }
        Json out = Json::array();
        for (const auto& [path, count] : roots) out.push(Json::object().set("path", path).set("trackCount", num(count)));
        return Json::object().set("folders", out);
    });
    def_async("gf/library.listFolder", [](const Call& c, Reply reply) {
        const std::string dir = local_path(c.required("folder"));
        background(
            [dir] {
                Json files = Json::array(), dirs = Json::array();
                std::error_code ec;
                std::vector<std::string> f, d;
                for (auto it = std::filesystem::directory_iterator(fs_path(dir), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
                    std::error_code e2;
                    (it->is_directory(e2) ? d : f).push_back(fs_utf8(it->path().filename()));
                }
                std::sort(f.begin(), f.end());
                std::sort(d.begin(), d.end());
                for (const auto& x : f) files.push(x);
                for (const auto& x : d) dirs.push(x);
                return Json::object().set("files", files).set("dirs", dirs);
            },
            reply);
    });
}

}
