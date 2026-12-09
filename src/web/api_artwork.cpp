#include "web/host.h"
#include "core/fs_util.h"
#include "mcp/mcp.h"

#include <filesystem>
#include <cstdlib>

namespace jsp::web {

namespace {

bool art_guid(const std::string& type, GUID& g) {
    const std::string t = type.empty() ? "front" : lower(type);
    if (t == "front" || t == "cover_front") g = album_art_ids::cover_front;
    else if (t == "back" || t == "cover_back") g = album_art_ids::cover_back;
    else if (t == "disc") g = album_art_ids::disc;
    else if (t == "icon") g = album_art_ids::icon;
    else if (t == "artist") g = album_art_ids::artist;
    else return false;
    return true;
}

GUID require_art(const std::string& type) {
    GUID g;
    if (!art_guid(type, g)) fail("INVALID_PARAMS", "unknown type");
    return g;
}

std::string url_type(const std::string& type) {
    const std::string t = type.empty() ? "front" : lower(type);
    if (t == "cover_front") return "front";
    if (t == "cover_back") return "back";
    return t;
}

std::string query_art(const metadb_handle_ptr& h, const GUID& g, bool extractorOnly) {
    if (!h.is_valid()) return {};
    abort_callback_dummy abort;
    try {
        album_art_data_ptr data;
        if (extractorOnly) {
            auto ext = album_art_extractor::g_open(nullptr, h->get_path(), abort);
            if (ext.is_valid()) data = ext->query(g, abort);
        } else {
            metadb_handle_list l;
            l.add_item(h);
            pfc::list_single_ref_t<GUID> ids(g);
            data = album_art_manager_v2::get()->open(l, ids, abort)->query(g, abort);
        }
        if (data.is_valid() && data->get_size()) return std::string((const char*)data->get_ptr(), data->get_size());
    } catch (...) {
    }
    return {};
}

std::string fb2k_url(const std::string& path, const std::string& type, long long maxSize) {
    std::string u = "fb2k://artwork/?path=" + percent_encode(path) + "&type=" + url_type(type);
    if (maxSize > 0) u += "&maxSize=" + std::to_string(maxSize);
    return u;
}

Json picture_result(const std::string& bytes, const std::string& type, const std::string& path, const char* source) {
    Json r = Json::object().set("type", type.empty() ? "front" : type);
    if (!path.empty()) r.set("path", path);
    if (bytes.empty()) return r.set("available", false);
    const std::string mime = sniff_image_mime(bytes);
    r.set("available", true).set("mimeType", mime).set("size", num(bytes.size())).set("dataUrl", "data:" + mime + ";base64," + pui::mcp::base64(bytes));
    if (source) r.set("source", source);
    return r;
}

void image_size(const std::string& d, int& w, int& h) {
    w = h = 0;
    auto b = [&](size_t i) { return (unsigned)(unsigned char)d[i]; };
    if (d.size() >= 24 && b(0) == 0x89 && d[1] == 'P') {
        w = (int)((b(16) << 24) | (b(17) << 16) | (b(18) << 8) | b(19));
        h = (int)((b(20) << 24) | (b(21) << 16) | (b(22) << 8) | b(23));
        return;
    }
    if (d.size() < 4 || b(0) != 0xFF || b(1) != 0xD8) return;
    size_t i = 2;
    while (i + 9 < d.size()) {
        if (b(i) != 0xFF) return;
        const unsigned marker = b(i + 1);
        const size_t len = (b(i + 2) << 8) | b(i + 3);
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            h = (int)((b(i + 5) << 8) | b(i + 6));
            w = (int)((b(i + 7) << 8) | b(i + 8));
            return;
        }
        i += 2 + len;
    }
}

metadb_handle_ptr playing() {
    metadb_handle_ptr h;
    playback_control::get()->get_now_playing(h);
    return h;
}

const char* kLyricTags[] = { "LYRICS", "UNSYNCEDLYRICS", "UNSYNCED LYRICS", "SYNCEDLYRICS", "LYRICS_SYNCED" };

}

JSP_WEB_API(register_artwork) {
    def_async("artwork.getCurrent", [](const Call& c, Reply reply) {
        const std::string type = c.str("type", "front");
        const GUID g = require_art(type);
        const metadb_handle_ptr h = playing();
        if (!h.is_valid()) return reply(Json::object().set("available", false).set("type", type).set("reason", "no_track"));
        const std::string p = handle_id(h);
        background(
            [=] {
                const std::string d = query_art(h, g, false);
                if (d.empty()) return Json::object().set("available", false).set("type", type).set("reason", "not_found").set("path", p);
                return picture_result(d, type, {}, "album_art_manager_v2");
            },
            reply);
    });
    def_async("artwork.getByPath", [](const Call& c, Reply reply) {
        const std::string path = c.required("path"), type = c.str("type", "front");
        const GUID g = require_art(type);
        background([=] { return picture_result(query_art(handle_from(path), g, true), type, path, nullptr); }, reply);
    });
    def_async("artwork.getForTrack", [](const Call& c, Reply reply) {
        const std::string path = c.required("path"), type = c.str("type", "front");
        const GUID g = require_art(type);
        background(
            [=] {
                const std::string d = query_art(handle_from(path), g, false);
                Json r = picture_result(d, type, path, nullptr);
                if (!d.empty()) {
                    int w, h;
                    image_size(d, w, h);
                    r.set("width", w).set("height", h);
                }
                return r;
            },
            reply);
    });
    def("artwork.getFb2kUrl", [](const Call& c) {
        const std::string type = c.str("type", "front");
        const metadb_handle_ptr h = playing();
        if (!h.is_valid()) return Json::object().set("available", false).set("type", url_type(type)).set("reason", "no_track");
        return Json::object().set("available", true).set("type", url_type(type)).set("dataUrl", fb2k_url(handle_id(h), type, c.integer("maxSize")));
    });
    def("artwork.getFb2kUrlByPath", [](const Call& c) {
        const std::string path = c.required("path"), type = c.str("type", "front");
        return Json::object().set("available", true).set("type", url_type(type)).set("path", path).set("dataUrl", fb2k_url(path, type, c.integer("maxSize")));
    });
    def("artwork.getFb2kUrlByPathBatch", [](const Call& c) {
        const std::string type = c.str("type", "front");
        const long long maxSize = c.integer("maxSize");
        const Json& paths = c.array("paths");
        const Json& items = c.array("items");
        if (paths.items().empty() == items.items().empty()) fail("INVALID_PARAMS", "exactly one of paths and items");
        Json rows = Json::array();
        for (const Json& e : (paths.items().empty() ? items : paths).items()) {
            const std::string p = e.is_string() ? e.as_string() : e["path"].as_string();
            const std::string t = e["type"].is_string() ? e["type"].as_string() : type;
            const long long m = e["maxSize"].is_number() ? (long long)e["maxSize"].as_number() : maxSize;
            GUID g;
            if (p.empty()) rows.push(Json::object().set("path", "").set("available", false).set("error", "invalid_path"));
            else if (!art_guid(t, g)) rows.push(Json::object().set("path", p).set("available", false).set("error", "invalid_type"));
            else rows.push(Json::object().set("path", p).set("available", true).set("type", url_type(t)).set("dataUrl", fb2k_url(p, t, m)));
        }
        return Json::object().set("artworks", rows);
    });
    def_async("artwork.getLyrics", [](const Call& c, Reply reply) {
        const std::string path = c.str("path");
        const metadb_handle_ptr h = path.empty() ? playing() : handle_from(path);
        if (!h.is_valid()) return reply(Json::object().set("available", false));
        background(
            [h] {
                metadb_info_container::ptr ic;
                file_info_impl fi;
                const file_info* info = nullptr;
                if (h->get_info_ref(ic)) info = &ic->info();
                else {
                    try {
                        abort_callback_dummy a;
                        input_info_reader::ptr r;
                        input_entry::g_open_for_info_read(r, nullptr, h->get_path(), a);
                        r->get_info(h->get_subsong_index(), fi, a);
                        info = &fi;
                    } catch (...) {
                    }
                }
                if (!info) return Json::object().set("available", false);
                for (const char* tag : kLyricTags) {
                    const std::string v = joined(meta_all(*info, tag), "\n");
                    if (v.empty()) continue;
                    const std::string t = tag;
                    const bool synced = icontains(t, "SYNCED") && t.rfind("UNSYNCED", 0) != 0;
                    return Json::object().set("available", true).set("tag", t).set("lyrics", v).set("synced", synced);
                }
                return Json::object().set("available", false);
            },
            reply);
    });
    def_async("artwork.getAvailableArtwork", [](const Call& c, Reply reply) {
        const std::string path = c.required("path");
        background(
            [path] {
                Json arts = Json::array(), sources = Json::array();
                const metadb_handle_ptr h = handle_from(path);
                const std::pair<const char*, GUID> kinds[] = { { "front", album_art_ids::cover_front }, { "back", album_art_ids::cover_back },
                                                               { "disc", album_art_ids::disc },         { "icon", album_art_ids::icon },
                                                               { "artist", album_art_ids::artist } };
                bool any = false;
                for (const auto& [name, g] : kinds)
                    if (!query_art(h, g, true).empty()) {
                        arts.push(Json::object().set("type", name).set("source", "embedded"));
                        any = true;
                    }
                if (any) sources.push("embedded");
                const std::string dir = dir_of(native_path(h.is_valid() ? h->get_path() : ""));
                std::error_code ec;
                for (const char* base : { "cover", "folder", "front", "album" })
                    for (const char* ext : { "jpg", "png" }) {
                        const std::string name = std::string(base) + "." + ext;
                        if (std::filesystem::exists(fs_path(join_path(dir, name)), ec)) sources.push("folder:" + name);
                    }
                return Json::object().set("available", any).set("artworks", arts).set("sources", sources);
            },
            reply);
    });
    def_async("artwork.getFolderImages", [](const Call& c, Reply reply) {
        const std::string dir = local_path(c.required("directory"));
        background(
            [dir] {
                Json images = Json::array();
                std::error_code ec;
                for (auto it = std::filesystem::directory_iterator(fs_path(dir), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
                    const std::string name = fs_utf8(it->path().filename());
                    const std::string ext = lower(name.substr(name.rfind('.') == std::string::npos ? name.size() : name.rfind('.') + 1));
                    if (ext != "jpg" && ext != "jpeg" && ext != "png" && ext != "gif" && ext != "bmp" && ext != "webp") continue;
                    std::error_code e2;
                    if (!it->is_regular_file(e2)) continue;
                    images.push(Json::object().set("name", name).set("path", join_path(dir, name)).set("size", (long long)it->file_size(e2)));
                }
                return Json::object().set("images", images);
            },
            reply);
    });
}

}
