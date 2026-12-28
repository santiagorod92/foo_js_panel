#include "web/host.h"
#include "core/fs_util.h"
#include "core/log.h"
#include "core/navidrome_rating_api.h"
#include "core/panel.h"
#include "core/platform.h"
#include "mcp/mcp.h"

#include <cstring>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <thread>
#include <tuple>
#include <cstdlib>

namespace jsp::web {

namespace {

const char* kLyricTags[] = { "LYRICS", "UNSYNCED LYRICS", "UNSYNCEDLYRICS", "SYNCEDLYRICS", "SYNCED LYRICS" };

bool type_ok(const std::string& type, bool synced) {
    if (type == "synced") return synced;
    if (type == "unsynced") return !synced;
    return true;
}

std::string safe_name(std::string s) {
    for (char& c : s)
        if (c == '/' || c == ':' || c == '\\') c = '_';
    return s;
}

std::string stem(const std::string& path) {
    std::string name = file_name(path);
    const std::size_t dot = name.rfind('.');
    if (dot != std::string::npos && dot > 0) name.resize(dot);
    return name;
}

std::string without_ext(const std::string& path) {
    const std::size_t dot = path.rfind('.'), slash = path.find_last_of("/\\");
    return dot != std::string::npos && (slash == std::string::npos || dot > slash) ? path.substr(0, dot) : path;
}

bool unsafe_file_name(const std::string& name) {
    return name.find('/') != std::string::npos || name.find('\\') != std::string::npos || name.find("..") != std::string::npos;
}

void write_tags(const metadb_handle_ptr& h, const Json& tags, std::function<void(unsigned)> done, const Json& replayGain = Json()) {
    std::map<std::string, std::vector<std::string>> set;
    for (const auto& k : tags.keys()) {
        const Json& v = tags[k];
        std::vector<std::string> vals;
        auto add = [&](const Json& x) {
            if (x.is_string() && !x.as_string().empty()) vals.push_back(x.as_string());
            else if (x.is_number() || x.is_bool()) vals.push_back(x.dump());
        };
        if (v.is_array())
            for (const Json& x : v.items()) add(x);
        else add(v);
        std::string name = k;
        for (char& ch : name) ch = (char)std::toupper((unsigned char)ch);
        set[name] = vals;
    }
    if (auto it = set.find("RATING"); it != set.end()) {
        navidrome::navidrome_rating_api::ptr rating;
        service_enum_t<navidrome::navidrome_rating_api> e;
        if (e.next(rating) && rating->is_navidrome_track(h)) {
            rating->set_rating_async(h, it->second.empty() ? 0 : std::atoi(it->second.front().c_str()));
            set.erase(it);
            if (set.empty() && !replayGain.is_object()) return done(0);
        }
    }
    metadb_handle_list l;
    l.add_item(h);
    const bool rg = replayGain.is_object();
    replaygain_info gain;
    gain.reset();
    if (rg) {
        if (replayGain["trackGain"].is_number()) gain.m_track_gain = (float)replayGain["trackGain"].as_number();
        if (replayGain["albumGain"].is_number()) gain.m_album_gain = (float)replayGain["albumGain"].as_number();
        if (replayGain["trackPeak"].is_number()) gain.m_track_peak = (float)replayGain["trackPeak"].as_number();
        if (replayGain["albumPeak"].is_number()) gain.m_album_peak = (float)replayGain["albumPeak"].as_number();
    }
    auto filter = file_info_filter::create([set, rg, gain](trackRef, t_filestats, file_info& info) {
        for (const auto& [name, vals] : set) {
            info.meta_remove_field(name.c_str());
            for (const auto& v : vals) info.meta_add(name.c_str(), v.c_str());
        }
        if (rg) info.set_replaygain(gain);
        return true;
    });
    metadb_io_v2::get()->update_info_async(l, filter, nullptr, metadb_io_v2::op_flag_delay_ui | metadb_io_v2::op_flag_background,
                                           fb2k::makeCompletionNotify([done](unsigned code) { done(code); }));
}

void emit_write_complete(const std::string& path, t_uint32 sub, unsigned code) {
    emit("metadata:writeComplete", Json::object()
                                       .set("operation", "write")
                                       .set("path", path)
                                       .set("subsong", num(sub))
                                       .set("code", (int)code)
                                       .set("success", code == 0)
                                       .set("status", code == 0 ? "success" : code == 1 ? "aborted" : "error"));
}

std::string image_ext(const std::string& d) {
    const std::string mime = sniff_image_mime(d);
    if (mime == "image/png") return "png";
    if (mime == "image/webp") return "webp";
    if (mime == "image/gif") return "gif";
    return "jpg";
}

bool art_guid(const std::string& type, GUID& g, std::string& fileBase) {
    const std::string t = type.empty() ? "front" : lower(type);
    if (t == "front" || t == "cover_front") g = album_art_ids::cover_front, fileBase = "cover";
    else if (t == "back" || t == "cover_back") g = album_art_ids::cover_back, fileBase = "back";
    else if (t == "disc") g = album_art_ids::disc, fileBase = "disc";
    else if (t == "icon") g = album_art_ids::icon, fileBase = "icon";
    else if (t == "artist") g = album_art_ids::artist, fileBase = "artist";
    else return false;
    return true;
}

struct Targets {
    bool file = false, embedded = false;
};

Targets targets(const Call& c, const char* fallback) {
    Targets t;
    Json list = c.array("target");
    if (list.items().empty()) list = Json::array().push(fallback);
    for (const Json& v : list.items()) {
        const std::string s = v.as_string();
        if (s == "file") t.file = true;
        else if (s == "embedded") t.embedded = true;
        else if (s == "all") t.file = t.embedded = true;
        else fail("INVALID_PARAMS", "unknown target");
    }
    return t;
}

Json without_success(Json r) {
    Json out = Json::object();
    for (const auto& k : r.keys())
        if (k != "success") out.set(k, r[k]);
    return out;
}

metadb_handle_list menu_handles(const Call& c, std::string& mode) {
    mode = c.str("mode", "auto");
    const Json& hs = c.array("handles");
    metadb_handle_list l;
    auto pm = playlist_manager::get();
    auto nowPlaying = [&] {
        metadb_handle_ptr h;
        if (playback_control::get()->get_now_playing(h)) l.add_item(h);
    };
    if (mode == "handles") l = handles_from(hs);
    else if (mode == "nowPlaying") nowPlaying();
    else if (mode == "selection") pm->activeplaylist_get_selected_items(l);
    else if (mode != "playlist") {
        if (!hs.items().empty()) {
            l = handles_from(hs);
            mode = "handles";
        } else {
            pm->activeplaylist_get_selected_items(l);
            mode = "selection";
            if (!l.get_count()) {
                nowPlaying();
                if (l.get_count()) mode = "nowPlaying";
            }
        }
    }
    return l;
}

menu_tree_item::ptr context_tree(const Call& c, std::string& mode, contextmenu_manager::ptr& keep) {
    const metadb_handle_list l = menu_handles(c, mode);
    keep = contextmenu_manager::get();
    if (mode == "playlist") keep->init_context_playlist(0);
    else keep->init_context(l, 0);
    contextmenu_manager_v2::ptr v2;
    if (!keep->cast(v2)) fail("NOT_SUPPORTED", "context menus are not available");
    return v2->build_menu();
}

struct MainRoot {
    std::string label;
    mainmenu_manager_v2::ptr manager;
    menu_tree_item::ptr tree;
};

std::vector<MainRoot> main_roots() {
    static const std::pair<const char*, const GUID*> groups[] = {
        { "File", &mainmenu_groups::file }, { "Edit", &mainmenu_groups::edit },       { "View", &mainmenu_groups::view },
        { "Playback", &mainmenu_groups::playback }, { "Library", &mainmenu_groups::library }, { "Help", &mainmenu_groups::help },
    };
    std::vector<MainRoot> out;
    for (const auto& [label, guid] : groups) {
        mainmenu_manager_v2::ptr v2;
        if (!standard_api_create_t<mainmenu_manager>()->service_query_t(v2)) fail("NOT_SUPPORTED", "the main menu is not available");
        try {
            v2->instantiate(*guid);
            out.push_back({ label, v2, v2->generate_menu(0) });
        } catch (const std::exception&) {
        }
    }
    return out;
}

Json tree_json(const menu_tree_item::ptr& item, const std::string& prefix, bool context) {
    Json out = Json::array();
    if (!item.is_valid()) return out;
    for (size_t i = 0; i < item->childCount(); i++) {
        auto c = item->childAt(i);
        if (!c.is_valid()) continue;
        if (c->isSeparator()) {
            out.push(Json::object().set("type", "separator"));
            continue;
        }
        const std::string label = c->name() ? c->name() : "";
        const std::string path = prefix.empty() ? label : prefix + "/" + label;
        const menu_flags_t f = c->flags();
        const bool enabled = !(f & menu_flags::disabled);
        Json d = Json::object()
                     .set("label", label)
                     .set("displayLabel", label)
                     .set("path", path)
                     .set("displayPath", path)
                     .set("flags", (long long)f)
                     .set("enabled", enabled)
                     .set("checked", (f & (menu_flags::checked | menu_flags::radiochecked)) != 0)
                     .set("radioChecked", (f & menu_flags::radiochecked) != 0)
                     .set("hidden", (f & menu_flags::defaulthidden) != 0);
        if (c->isSubmenu()) {
            d.set("type", "submenu").set("children", tree_json(c, path, context));
        } else {
            const GUID g = c->commandGuid(), s = c->subCommandGuid();
            const bool hasGuid = g != pfc::guid_null, hasSub = s != pfc::guid_null;
            d.set("type", "command").set("available", enabled).set("commandId", (long long)c->commandID());
            if (hasGuid) d.set("guid", guid_string(g));
            if (hasSub) d.set("subGuid", guid_string(s));
            d.set("source", context ? (hasSub ? "contextmenu_dynamic" : "contextmenu_static") : (hasSub ? "mainmenu_dynamic" : "mainmenu_static"));
            d.set("executable", hasGuid);
            if (!hasGuid) d.set("unaddressableReason", "noStableIdentifier");
        }
        out.push(d);
    }
    return out;
}

menu_tree_item::ptr find_by_id(const menu_tree_item::ptr& item, uint32_t id) {
    if (!item.is_valid()) return nullptr;
    for (size_t i = 0; i < item->childCount(); i++) {
        auto c = item->childAt(i);
        if (!c.is_valid()) continue;
        if (c->isCommand() && c->commandID() == id) return c;
        if (c->isSubmenu())
            if (auto r = find_by_id(c, id); r.is_valid()) return r;
    }
    return nullptr;
}

std::string norm_label(std::string s) {
    for (const char* drop : { "...", "\xE2\x80\xA6", "&" }) {
        std::size_t at;
        while ((at = s.find(drop)) != std::string::npos) s.erase(at, std::strlen(drop));
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
    return lower(s);
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i <= s.size()) {
        const std::size_t j = std::min(s.find(sep, i), s.size());
        out.push_back(s.substr(i, j - i));
        i = j + 1;
    }
    return out;
}

void find_by_path(const menu_tree_item::ptr& item, const std::vector<std::string>& want, std::vector<std::string>& labels, std::vector<menu_tree_item::ptr>& hits,
                  std::vector<std::string>& hitPaths) {
    for (size_t i = 0; i < item->childCount(); i++) {
        auto c = item->childAt(i);
        if (!c.is_valid() || c->isSeparator()) continue;
        labels.push_back(norm_label(c->name() ? c->name() : ""));
        if (c->isSubmenu()) find_by_path(c, want, labels, hits, hitPaths);
        else if (labels.size() >= want.size() && std::equal(want.begin(), want.end(), labels.end() - (long)want.size()) &&
                 (want.size() == 1 || labels.size() == want.size())) {
            hits.push_back(c);
            std::string p;
            for (const auto& l : labels) p += (p.empty() ? "" : "/") + l;
            hitPaths.push_back(p);
        }
        labels.pop_back();
    }
}

struct HttpTask {
    std::shared_ptr<abort_callback_impl> abort = std::make_shared<abort_callback_impl>();
};
std::map<std::string, HttpTask> g_http;
int g_httpSeq = 0;

Json http_result(const HttpResponse& r, bool b64) {
    Json headers = Json::object();
    for (const auto& [k, v] : r.headers) headers.set(lower(k), v);
    return Json::object().set("status", r.status).set("headers", headers).set("body", b64 ? pui::mcp::base64(r.text) : r.text).set("responseType", b64 ? "base64" : "text");
}

void send_http(const Call& c, Reply reply, const char* method) {
    const std::string url = c.required("url");
    const std::string scheme = lower(url.substr(0, url.find(':')));
    if (scheme != "http" && scheme != "https") fail("INVALID_PARAMS", "only http and https URLs");
    HttpRequest req;
    req.method = method;
    req.url = url;
    const Json& headers = c.object("headers");
    for (const auto& k : headers.keys()) {
        const std::string v = headers[k].is_string() ? headers[k].as_string() : headers[k].dump();
        if (k.find_first_of("\r\n") != std::string::npos || v.find_first_of("\r\n") != std::string::npos) continue;
        req.headers.push_back(k + ": " + v);
    }
    if (req.method == "POST") {
        const Json& body = c["body"];
        if (body.is_string()) req.body = body.as_string();
        else if (body.is_object() || body.is_array()) {
            req.body = body.dump();
            bool typed = false;
            for (const auto& h : req.headers) typed |= lower(h).rfind("content-type:", 0) == 0;
            if (!typed) req.headers.push_back("Content-Type: application/json");
        }
    }
    const std::string rt = c.str("responseType", "text");
    const bool b64 = rt == "base64" || rt == "arraybuffer" || rt == "binary";
    const bool async = c.flag("async", true);
    const std::string rid = "http-" + std::to_string(++g_httpSeq);
    auto abort = g_http[rid].abort;
    std::thread([req, abort, rid, async, b64, reply] {
        const HttpResponse r = http_fetch(req, *abort);
        const bool cancelled = abort->is_aborting();
        post([r, rid, async, b64, reply, cancelled] {
            g_http.erase(rid);
            const bool failed = !r.error.empty() || cancelled;
            if (!async) {
                if (failed) reply(error_envelope(cancelled ? "CANCELLED" : "OPERATION_FAILED", cancelled ? "cancelled" : r.error));
                else reply(http_result(r, b64));
                return;
            }
            Json ev = failed ? Json::object().set("success", false).set("error", cancelled ? std::string("cancelled") : r.error).set("code", cancelled ? "CANCELLED" : "OPERATION_FAILED")
                             : http_result(r, b64).set("success", true);
            if (cancelled) ev.set("cancelled", true);
            emit("http:response", ev.set("requestId", rid));
        });
    }).detach();
    if (async) reply(Json::object().set("requestId", rid).set("async", true));
}

AsyncHandler lyrics_get() {
    return [](const Call& c, Reply reply) {
        std::string path = c.str("path");
        metadb_handle_ptr h;
        if (!path.empty()) h = handle_from(path);
        else {
            if (!playback_control::get()->get_now_playing(h)) fail("NO_ACTIVE_ITEM", "nothing is playing");
            path = handle_id(h);
        }
        const std::string source = c.str("source", "any"), type = c.str("type", "any"), format = c.str("format", "any"), filename = c.str("filename");
        background(
            [=] {
                metadb_info_container::ptr ic;
                const bool hasInfo = h.is_valid() && h->get_info_ref(ic);
                if (source != "file" && hasInfo)
                    for (const char* tag : kLyricTags) {
                        const std::string v = joined(meta_all(ic->info(), tag), "\n");
                        if (v.empty()) continue;
                        const bool synced = looks_synced(v);
                        if (!type_ok(type, synced)) continue;
                        Json r = Json::object().set("available", true).set("path", path).set("source", "embedded").set("lyrics", v).set("synced", synced);
                        if (type != "any") r.set("tagName", tag);
                        return r;
                    }
                if (source != "embedded" && h.is_valid()) {
                    const std::string audio = native_path(h->get_path());
                    const std::string dir = dir_of(audio);
                    std::vector<std::string> cands;
                    if (!filename.empty() && !unsafe_file_name(filename)) cands.push_back(join_path(dir, filename));
                    else {
                        std::vector<std::string> exts = format == "lrc" ? std::vector<std::string>{ "lrc" } : format == "txt" ? std::vector<std::string>{ "txt" } : std::vector<std::string>{ "lrc", "txt" };
                        std::vector<std::string> stems;
                        if (!h->get_subsong_index()) stems.push_back(stem(audio));
                        if (hasInfo) {
                            const std::string a = meta_first(ic->info(), "artist"), t = meta_first(ic->info(), "title");
                            if (!a.empty() && !t.empty()) stems.push_back(safe_name(a + " - " + t));
                        }
                        for (const auto& ext : exts)
                            for (const auto& s : stems) cands.push_back(join_path(dir, s + "." + ext));
                    }
                    for (const auto& f : cands) {
                        const std::string v = read_file(f);
                        if (v.empty()) continue;
                        const bool synced = looks_synced(v);
                        if (!type_ok(type, synced)) continue;
                        return Json::object().set("available", true).set("path", path).set("source", "file").set("sourcePath", f).set("lyrics", v).set("synced", synced);
                    }
                }
                return Json::object().set("available", false).set("path", path);
            },
            reply);
    };
}

}

JSP_WEB_API(register_media) {
    def_async("lyrics.get", lyrics_get());
    def_async("lyrics.save", [](const Call& c, Reply reply) {
        const std::string path = c.required("path"), lyrics = c.str("lyrics");
        const Targets t = targets(c, "file");
        const metadb_handle_ptr h = handle_from(path);
        if (!h.is_valid()) fail("INVALID_PATH", "invalid path");
        Json fileResult;
        if (t.file) {
            const std::string audio = native_path(h->get_path());
            const std::string name = c.str("filename");
            if (!name.empty() && unsafe_file_name(name)) fail("INVALID_PARAMS", "invalid filename");
            const std::string target = !name.empty() ? join_path(dir_of(audio), name) : without_ext(audio) + "." + c.str("format", looks_synced(lyrics) ? "lrc" : "txt");
            fileResult = write_file(target, lyrics) ? Json::object().set("success", true).set("savedTo", target) : error_envelope("OPERATION_FAILED", "the file cannot be written");
        }
        if (!t.embedded) {
            if (fileResult["success"].as_bool()) return reply(Json::object().set("savedTo", fileResult["savedTo"]));
            return reply(fileResult);
        }
        std::string tag = c.str("tagName", looks_synced(lyrics) ? "LYRICS" : "UNSYNCED LYRICS");
        for (char& ch : tag) ch = (char)std::toupper((unsigned char)ch);
        const t_uint32 sub = h->get_subsong_index();
        write_tags(h, Json::object().set(tag, lyrics), [path, sub](unsigned code) { emit_write_complete(path, sub, code); });
        Json receipt = Json::object()
                           .set("success", true)
                           .set("dispatched", true)
                           .set("path", path)
                           .set("handlePath", native_path(h->get_path()))
                           .set("subsong", num(sub))
                           .set("tagsApplied", Json::object().set(tag, lyrics))
                           .set("tagsSet", lyrics.empty() ? 0 : 1)
                           .set("tagsRemoved", lyrics.empty() ? 1 : 0);
        if (t.file) return reply(Json::object().set("results", Json::object().set("file", fileResult).set("embedded", receipt)));
        reply(without_success(receipt));
    });
    def("metadata.writeBatch", [](const Call& c) {
        const Json& items = c.array("items");
        for (const Json& it : items.items())
            if (!it["path"].is_string()) fail("INVALID_PARAMS", "every entry needs a path");
        Json errors = Json::array();
        size_t good = 0;
        for (const Json& it : items.items()) {
            const std::string path = it["path"].as_string();
            if (!it["tags"].is_object()) {
                errors.push(Json::object().set("path", path).set("error", "Missing tags"));
                continue;
            }
            metadb_handle_ptr h = handle_from(path);
            if (it["cueIndex"].is_number() && it["cueIndex"].as_number() >= 0) h = metadb::get()->handle_create(fb2k_path(path).c_str(), (t_uint32)it["cueIndex"].as_number());
            if (!h.is_valid()) {
                errors.push(Json::object().set("path", path).set("error", "invalid path"));
                continue;
            }
            const t_uint32 sub = h->get_subsong_index();
            write_tags(h, it["tags"], [path, sub](unsigned code) { emit_write_complete(path, sub, code); });
            good++;
        }
        return Json::object().set("successCount", num(good)).set("failCount", num(errors.items().size())).set("errors", errors);
    });
    def_async("metadata.embedArtwork", [](const Call& c, Reply reply) {
        const std::string path = c.required("path"), type = c.str("type", "front");
        GUID g;
        std::string base;
        if (!art_guid(type, g, base)) fail("INVALID_PARAMS", "unknown type");
        const std::string img = base64_decode(c.str("imageData"));
        if (img.empty()) fail("INVALID_PARAMS", "imageData decodes to nothing");
        const Targets t = targets(c, "embedded");
        const std::string filename = c.str("filename");
        if (!filename.empty() && unsafe_file_name(filename)) fail("INVALID_PARAMS", "invalid filename");
        const metadb_handle_ptr h = handle_from(path);
        if (!h.is_valid()) fail("INVALID_PATH", "invalid path");
        const std::string fbPath = h->get_path();
        background(
            [=] {
                Json fileR, embR;
                if (t.file) {
                    const std::string target = join_path(dir_of(native_path(fbPath.c_str())), filename.empty() ? base + "." + image_ext(img) : filename);
                    fileR = write_file(target, img) ? Json::object().set("success", true).set("path", path).set("type", type).set("size", num(img.size())).set("savedTo", target)
                                                    : error_envelope("OPERATION_FAILED", "the file cannot be written");
                }
                if (t.embedded) {
                    try {
                        abort_callback_dummy abort;
                        auto ed = album_art_editor::g_open(nullptr, fbPath.c_str(), abort);
                        ed->set(g, album_art_data_impl::g_create(img.data(), img.size()), abort);
                        ed->commit(abort);
                        embR = Json::object().set("success", true).set("path", path).set("type", type).set("size", num(img.size()));
                    } catch (const std::exception& e) {
                        embR = error_envelope("OPERATION_FAILED", e.what());
                    }
                    post([h] {
                        metadb_handle_list l;
                        l.add_item(h);
                        metadb_io::get()->dispatch_refresh(l);
                    });
                }
                if (t.file && t.embedded) {
                    Json res = Json::object().set("path", path).set("type", type).set("results", Json::object().set("file", fileR).set("embedded", embR));
                    if (fileR["success"].as_bool() && embR["success"].as_bool()) return res;
                    Json e = error_envelope("OPERATION_FAILED", "a target failed");
                    for (const auto& k : res.keys()) e.set(k, res[k]);
                    return e;
                }
                const Json& one = t.file ? fileR : embR;
                return one["success"].as_bool() ? without_success(one) : one;
            },
            reply);
    });

    def("menu.getMainMenu", [](const Call& c) {
        Json items = Json::array();
        for (const MainRoot& r : main_roots())
            items.push(Json::object()
                           .set("label", r.label)
                           .set("displayLabel", r.label)
                           .set("path", r.label)
                           .set("displayPath", r.label)
                           .set("type", "submenu")
                           .set("enabled", true)
                           .set("children", tree_json(r.tree, r.label, false)));
        const std::string root = c.str("root");
        bool matched = root.empty();
        std::string rootLabel;
        if (!root.empty()) {
            const Json* level = &items;
            const Json* found = nullptr;
            for (const auto& part : split(root, '/')) {
                found = nullptr;
                for (const Json& n : level->items())
                    if (n["type"].as_string() == "submenu" && norm_label(n["label"].as_string()) == norm_label(part)) {
                        found = &n;
                        break;
                    }
                if (!found) break;
                level = &(*found)["children"];
            }
            if (found) {
                rootLabel = (*found)["label"].as_string();
                items = Json((*found)["children"]);
                matched = true;
            }
        }
        return Json::object()
            .set("root", rootLabel)
            .set("requestedRoot", root)
            .set("rootMatched", matched)
            .set("locale", c.str("locale", "auto"))
            .set("i18n", c.flag("i18n", true))
            .set("withAvailability", c.flag("withAvailability"))
            .set("items", items);
    });
    def("menu.runMainMenuCommand", [](const Call& c) {
        const std::string cmd = c.required("command");
        GUID g, s;
        if (cmd.find('-') != std::string::npos && parse_guid(cmd, g)) {
            const std::string sub = c.str("subGuid");
            bool ran;
            if (!sub.empty()) {
                if (!parse_guid(sub, s)) fail("INVALID_PARAMS", "invalid subGuid");
                ran = mainmenu_commands::g_execute_dynamic(g, s);
            } else {
                ran = mainmenu_commands::g_execute(g);
            }
            if (!ran) fail("NOT_FOUND", "no such command");
            Json r = Json::object().set("guid", guid_string(g)).set("dynamic", !sub.empty()).set("completion", "unknown");
            if (!sub.empty()) r.set("subGuid", guid_string(s));
            return r;
        }
        const std::vector<MainRoot> roots = main_roots();
        std::vector<std::string> want;
        for (const auto& p : split(cmd, '/')) want.push_back(norm_label(p));
        std::vector<menu_tree_item::ptr> hits;
        std::vector<std::string> paths;
        for (const MainRoot& r : roots) {
            std::vector<std::string> labels = { norm_label(r.label) };
            find_by_path(r.tree, want, labels, hits, paths);
        }
        if (hits.empty()) fail("NOT_FOUND", "no such command");
        if (hits.size() > 1) {
            Json cands = Json::array();
            for (size_t i = 0; i < hits.size(); i++)
                cands.push(Json::object().set("name", hits[i]->name() ? hits[i]->name() : "").set("displayLabel", paths[i]).set("guid", guid_string(hits[i]->commandGuid())));
            return error_envelope("MENU_MATCH_AMBIGUOUS", "several commands match").set("candidates", cands);
        }
        if (hits[0]->flags() & menu_flags::disabled) fail("MENU_ITEM_DISABLED", "the command is disabled");
        hits[0]->execute(nullptr);
        return Json::object().set("guid", guid_string(hits[0]->commandGuid())).set("source", "v2-tree").set("completion", "unknown");
    });
    def("menu.getContextMenu", [](const Call& c) {
        std::string mode;
        contextmenu_manager::ptr keep;
        auto tree = context_tree(c, mode, keep);
        return Json::object()
            .set("mode", mode)
            .set("locale", c.str("locale", "auto"))
            .set("i18n", c.flag("i18n", true))
            .set("withAvailability", c.flag("withAvailability"))
            .set("items", tree_json(tree, "", true));
    });
    def("menu.runContextCommandById", [](const Call& c) {
        std::string mode;
        contextmenu_manager::ptr keep;
        auto tree = context_tree(c, mode, keep);
        auto item = find_by_id(tree, (uint32_t)c.integer("id", -1));
        if (!item.is_valid()) fail("NOT_FOUND", "no such command");
        if (item->flags() & menu_flags::disabled) fail("MENU_ITEM_DISABLED", "the command is disabled");
        item->execute(nullptr);
        return Json::object().set("completion", "unknown");
    });
    def("menu.showNativePopup", [](const Call& c) {
        std::string mode;
        contextmenu_manager::ptr keep;
        auto source = menu_tree_source(context_tree(c, mode, keep));
        const Menu menu = source->build(1, -1);
        const std::string window = c.window();
        post([source, menu, keep, window] {
            const int id = popup_menu(find_window(window), menu);
            if (id > 0) source->execute(id - 1);
        });
        return Json();
    });

    def_async("http.get", [](const Call& c, Reply reply) { send_http(c, reply, "GET"); });
    def_async("http.post", [](const Call& c, Reply reply) { send_http(c, reply, "POST"); });
    def("http.abort", [](const Call& c) {
        const std::string rid = c.required("requestId");
        auto it = g_http.find(rid);
        if (it != g_http.end()) it->second.abort->abort();
        return Json::object().set("requestId", rid).set("cancelled", it != g_http.end());
    });

    def("dnd.getPathsAsync", [](const Call& c) {
        WebWindow* w = find_window(c.window());
        if (!w) fail("NOT_FOUND", "no window");
        return w->drop();
    });

    for (const char* m : { "taskbar.setProgress", "taskbar.setThumbnailButtons", "taskbar.updateButton", "taskbar.setOverlayIcon", "tray.create", "tray.destroy",
                           "tray.setCloseToTray", "tray.setMenuItemState", "tray.setMenuZones", "tray.setMinimizeToTray", "tray.setTooltip", "tray.setIcon" })
        def(m, [](const Call&) -> Json { fail("NOT_SUPPORTED", "taskbar and tray integration is not available"); });
}


namespace {

struct GfMenu {
    contextmenu_manager::ptr keep;
    std::vector<mainmenu_manager_v2::ptr> managers;
    std::vector<menu_tree_item::ptr> commands;
};
std::map<int, GfMenu> g_gfMenus;
int g_gfMenuSeq = 0;

void flatten(const menu_tree_item::ptr& item, int level, Json& items, GfMenu& m) {
    if (!item.is_valid() || level > 16) return;
    for (size_t i = 0; i < item->childCount(); i++) {
        auto c = item->childAt(i);
        if (!c.is_valid()) continue;
        const menu_flags_t f = c->flags();
        if (f & menu_flags::defaulthidden) continue;
        Json d = Json::object().set("level", level).set("label", c->name() ? c->name() : "").set("enabled", !(f & menu_flags::disabled))
                     .set("checked", (f & (menu_flags::checked | menu_flags::radiochecked)) != 0);
        if (c->isSeparator()) items.push(d.set("kind", "separator"));
        else if (c->isSubmenu()) {
            items.push(d.set("kind", "submenu"));
            flatten(c, level + 1, items, m);
        } else {
            m.commands.push_back(c);
            items.push(d.set("kind", "command").set("id", num(m.commands.size())));
        }
    }
}

}

void menus_stop() {
    g_gfMenus.clear();
    g_gfMenuSeq = 0;
}

namespace {

class MenusQuit : public initquit {
    void on_quit() override { menus_stop(); }
};
FB2K_SERVICE_FACTORY(MenusQuit);

}

namespace {

int keep_menu(GfMenu m) {
    const int token = ++g_gfMenuSeq;
    g_gfMenus[token] = std::move(m);
    while (g_gfMenus.size() > 4) g_gfMenus.erase(g_gfMenus.begin());
    return token;
}

void run_menu(const Call& c) {
    auto it = g_gfMenus.find((int)c.integer("token"));
    const long long id = c.integer("id");
    if (it == g_gfMenus.end() || id < 1 || (size_t)id > it->second.commands.size()) fail("NOT_FOUND", "the menu is gone; list it again");
    it->second.commands[(size_t)id - 1]->execute(nullptr);
}

menu_tree_item::ptr gf_context(const Call& c, GfMenu& m) {
    m.keep = contextmenu_manager::get();
    if (c.flag("nowPlaying")) {
        metadb_handle_ptr h;
        metadb_handle_list l;
        if (playback_control::get()->get_now_playing(h)) l.add_item(h);
        m.keep->init_context(l, 0);
    } else if (c.has("playlist")) {
        const t_size pl = find_playlist(c.str("playlist"));
        if (pl == pfc_infinite) fail("NOT_FOUND", "no such playlist");
        metadb_handle_list l;
        playlist_manager::get()->playlist_get_selected_items(pl, l);
        m.keep->init_context(l, 0);
    } else {
        m.keep->init_context(gf_handles(c.array("tracks")), 0);
    }
    contextmenu_manager_v2::ptr v2;
    if (!m.keep->cast(v2)) fail("UNSUPPORTED", "context menus are not available");
    return v2->build_menu();
}

std::string art_type_name(const std::string& t) { return t == "back" || t == "disc" || t == "artist" ? t : "front"; }

}

JSP_WEB_API(register_gf_media) {
    def("gf/menu.context", [](const Call& c) {
        GfMenu m;
        Json items = Json::array();
        flatten(gf_context(c, m), 0, items, m);
        return Json::object().set("token", keep_menu(std::move(m))).set("items", items);
    });
    def("gf/menu.runContext", [](const Call& c) {
        run_menu(c);
        return Json();
    });
    def("gf/menu.main", [](const Call&) {
        GfMenu m;
        Json items = Json::array();
        for (MainRoot& r : main_roots()) {
            items.push(Json::object().set("level", 0).set("kind", "submenu").set("label", r.label).set("enabled", true).set("checked", false));
            flatten(r.tree, 1, items, m);
            m.managers.push_back(r.manager);
        }
        return Json::object().set("token", keep_menu(std::move(m))).set("items", items);
    });
    def("gf/menu.runMain", [](const Call& c) {
        run_menu(c);
        return Json();
    });
    def("gf/menu.popup", [](const Call& c) {
        GfMenu m;
        auto source = menu_tree_source(gf_context(c, m));
        const Menu menu = source->build(1, -1);
        const int id = popup_menu(find_window(c.window()), menu);
        if (id > 0) source->execute(id - 1);
        return Json::object().set("chosen", id > 0);
    });
    def_async("gf/tags.write", [](const Call& c, Reply reply) {
        const Json items = c.array("items");
        auto pending = std::make_shared<size_t>(0);
        auto worst = std::make_shared<unsigned>(0);
        std::vector<std::tuple<metadb_handle_ptr, Json, Json>> jobs;
        for (const Json& it : items.items()) {
            const metadb_handle_ptr h = gf_handle(it["track"]);
            if (!h.is_valid()) continue;
            const Json set = it["set"].is_object() ? it["set"] : Json::object();
            const Json gain = it["replayGain"].is_object() ? it["replayGain"] : it["clearReplayGain"].as_bool() ? Json::object() : Json();
            jobs.push_back({ h, set, gain });
        }
        if (jobs.empty()) return reply(Json::object().set("status", "done"));
        *pending = jobs.size();
        for (auto& [h, set, gain] : jobs)
            write_tags(
                h, set,
                [pending, worst, reply](unsigned code) {
                    *worst = std::max(*worst, code);
                    if (--*pending == 0) reply(Json::object().set("status", *worst == 0 ? "done" : *worst == 1 ? "aborted" : "error"));
                },
                gain);
    });
    def_async("gf/art.embed", [](const Call& c, Reply reply) {
        const metadb_handle_ptr h = gf_handle(c["track"]);
        if (!h.is_valid()) fail("INVALID_PARAMS", "no track");
        GUID g;
        std::string base;
        art_guid(art_type_name(c.str("type")), g, base);
        const std::string img = base64_decode(c.str("image"));
        if (img.empty()) fail("INVALID_PARAMS", "no image");
        const std::string path = h->get_path();
        background(
            [h, g, img, path] {
                abort_callback_dummy abort;
                auto ed = album_art_editor::g_open(nullptr, path.c_str(), abort);
                ed->set(g, album_art_data_impl::g_create(img.data(), img.size()), abort);
                ed->commit(abort);
                post([h] {
                    metadb_handle_list l;
                    l.add_item(h);
                    metadb_io::get()->dispatch_refresh(l);
                });
                return Json();
            },
            reply);
    });
    def("gf/art.saveFile", [](const Call& c) {
        const metadb_handle_ptr h = gf_handle(c["track"]);
        if (!h.is_valid()) fail("INVALID_PARAMS", "no track");
        const std::string name = c.str("name", "cover.jpg");
        if (unsafe_file_name(name)) fail("INVALID_PARAMS", "invalid name");
        const std::string target = join_path(dir_of(native_path(h->get_path())), name);
        if (!write_file(target, base64_decode(c.str("image")))) fail("IO", "the file cannot be written");
        return Json::object().set("path", target);
    });
    def_async("gf/art.folderImages", [](const Call& c, Reply reply) {
        const std::string dir = local_path(c.required("folder"));
        background(
            [dir] {
                Json images = Json::array();
                std::error_code ec;
                for (auto it = std::filesystem::directory_iterator(fs_path(dir), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
                    const std::string name = fs_utf8(it->path().filename());
                    const std::string ext = lower(name.substr(name.rfind('.') == std::string::npos ? name.size() : name.rfind('.') + 1));
                    std::error_code e2;
                    if (!it->is_regular_file(e2) || (ext != "jpg" && ext != "jpeg" && ext != "png" && ext != "webp" && ext != "gif" && ext != "bmp")) continue;
                    const std::string full = join_path(dir, name);
                    const auto when = it->last_write_time(e2);
                    const long long ms = e2 ? 0 : (long long)std::chrono::time_point_cast<std::chrono::milliseconds>(when - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now()).time_since_epoch().count();
                    images.push(Json::object().set("name", name).set("size", (long long)it->file_size(e2)).set("modified", ms).set("url", "/~art/file?path=" + percent_encode(full)));
                }
                return Json::object().set("images", images);
            },
            reply);
    });
    def("gf/art.writeFile", [](const Call& c) {
        const std::string name = c.required("name");
        if (unsafe_file_name(name)) fail("INVALID_PARAMS", "invalid name");
        const std::string target = join_path(local_path(c.required("folder")), name);
        if (!write_file(target, base64_decode(c.str("image")))) fail("IO", "the file cannot be written");
        return Json::object().set("path", target);
    });
    def("gf/art.recycleFile", [](const Call& c) {
        const std::string name = c.required("name");
        if (unsafe_file_name(name)) fail("INVALID_PARAMS", "invalid name");
        return Json::object().set("removed", ui::move_to_trash(join_path(local_path(c.required("folder")), name)));
    });
    def_async("gf/lyrics.readFile", [](const Call& c, Reply reply) {
        const metadb_handle_ptr h = gf_handle(c["track"]);
        if (!h.is_valid()) fail("INVALID_PARAMS", "no track");
        const std::string ext = c.str("ext");
        background(
            [h, ext] {
                const std::string audio = native_path(h->get_path());
                std::vector<std::string> exts = ext.empty() ? std::vector<std::string>{ "lrc", "txt" } : std::vector<std::string>{ ext };
                for (const auto& e : exts) {
                    const std::string f = without_ext(audio) + "." + e;
                    const std::string text = read_file(f);
                    if (!text.empty()) return Json::object().set("found", true).set("text", text).set("path", f);
                }
                return Json::object().set("found", false);
            },
            reply);
    });
    def("gf/lyrics.saveFile", [](const Call& c) {
        const metadb_handle_ptr h = gf_handle(c["track"]);
        if (!h.is_valid()) fail("INVALID_PARAMS", "no track");
        const std::string target = without_ext(native_path(h->get_path())) + "." + (c.str("ext") == "txt" ? "txt" : "lrc");
        if (!write_file(target, c.str("text"))) fail("IO", "the file cannot be written");
        return Json::object().set("path", target);
    });
    def_async("gf/net.fetch", [](const Call& c, Reply reply) {
        const std::string url = c.required("url");
        const std::string scheme = lower(url.substr(0, url.find(':')));
        if (scheme != "http" && scheme != "https") fail("INVALID_PARAMS", "only http and https URLs");
        HttpRequest req;
        req.method = lower(c.str("method", "GET")) == "post" ? "POST" : "GET";
        req.url = url;
        req.body = c.str("body");
        const Json& headers = c.object("headers");
        for (const auto& k : headers.keys()) {
            const std::string v = headers[k].is_string() ? headers[k].as_string() : headers[k].dump();
            if (k.find_first_of("\r\n") == std::string::npos && v.find_first_of("\r\n") == std::string::npos) req.headers.push_back(k + ": " + v);
        }
        const bool b64 = c.str("encoding") == "base64";
        std::thread([req, b64, reply] {
            abort_callback_impl abort;
            const double started = now_ms();
            const HttpResponse r = http_fetch(req, abort);
            if (const double ms = now_ms() - started; ms >= 250) {
                const std::size_t host = req.url.find("://") + 3, end = req.url.find_first_of("/?#", host);
                std::string cache = "no cache headers";
                for (const auto& [k, v] : r.headers)
                    if (lower(k) == "cache-control") cache = "cache-control: " + v;
                log::info("web", "net.fetch " + req.url.substr(host, end - host) + " answered " + std::to_string(r.status) + " in " + std::to_string((long long)ms) + " ms (" + cache + ")");
            }
            if (!r.error.empty()) return reply(error_envelope("NETWORK", r.error));
            Json h = Json::object();
            for (const auto& [k, v] : r.headers) h.set(lower(k), v);
            reply(Json::object().set("status", r.status).set("headers", h).set("body", b64 ? pui::mcp::base64(r.text) : r.text).set("url", req.url));
        }).detach();
    });
}

}
