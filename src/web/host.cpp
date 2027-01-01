#include "web/host.h"
#include "core/disk_store.h"
#include "core/fs_util.h"
#include "core/log.h"
#include "core/packages.h"
#include "core/panel.h"
#include "core/prefs_model.h"
#include "core/settings.h"
#include "gfx/canvas.h"
#include "mcp/mcp.h"
#include "web/pool.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace jsp::web {

void playback_tick();
void audio_stop();
void power_stop();

namespace {

constexpr GUID kTemplateGuid = { 0x2D6B9E14, 0x7C30, 0x4A85, { 0x9F, 0x42, 0x0B, 0x81, 0xE6, 0x5D, 0xA3, 0x27 } };
cfg_string cfg_template(kTemplateGuid, "");

std::string g_root;
bool g_rootKnown = false;
fb2k::objRef g_tick, g_watch;
bool g_started = false;
unsigned long long g_templateStamp = 0;
constexpr int kPreviewSize = 960;
constexpr double kPreviewDelayMs = 3000, kPreviewWaitMs = 60000;
double g_previewAt = 0, g_previewBy = 0;
std::string g_previewWindow;

unsigned long long template_stamp() {
    const std::string root = template_root();
    std::string list = root;
    for (const std::string& rel : PrefsModel::template_files(root)) {
        std::error_code ec;
        const std::filesystem::path p = fs_path(root) / fs_path(rel);
        const auto size = std::filesystem::file_size(p, ec);
        const auto when = std::filesystem::last_write_time(p, ec).time_since_epoch().count();
        list += "\n" + rel + "|" + std::to_string(size) + "|" + std::to_string((long long)when);
    }
    return fnv1a(list);
}

void watch_template() {
    if (!hot_reload() || windows().empty()) return;
    const unsigned long long stamp = template_stamp();
    if (stamp == g_templateStamp) return;
    const bool first = g_templateStamp == 0;
    g_templateStamp = stamp;
    if (first) return;
    log::info("web", "reloading the Web UI: a file of " + file_name(template_root()) + " changed");
    for (WebWindow* w : windows()) w->reload();
}

void schedule_preview(const std::string& window) {
    const WebWindow* w = find_window(window);
    if (!w || !(w->main || (w->panel && !find_window("main")))) return;
    g_previewWindow = window;
    g_previewAt = now_ms() + kPreviewDelayMs;
    g_previewBy = g_previewAt + kPreviewWaitMs;
}

void save_preview() {
    const double now = now_ms();
    if (g_previewAt <= 0 || now < g_previewAt) return;
    WebWindow* w = find_window(g_previewWindow);
    const std::string root = template_root();
    if (!w || root.empty() || !PrefsModel::template_preview_file(root).empty()) {
        g_previewAt = 0;
        return;
    }
    if ((!playback_control::get()->is_playing() && now < g_previewBy) || w->state().minimized) {
        g_previewAt = now + 2000;
        return;
    }
    g_previewAt = 0;
    w->capture([root](std::string png) {
        if (png.empty()) return log::info("web", "no preview of " + file_name(root) + ": the page couldn't be captured");
        if (template_root() != root) return;
        std::string mime;
        const std::string image = scale_image(png, kPreviewSize, mime), path = template_preview_path(root);
        std::error_code ec;
        std::filesystem::create_directories(fs_path(dir_of(path)), ec);
        if (write_file(path, image)) log::info("web", "saved the preview of " + file_name(root) + " to " + path);
        else log::warn("web", "couldn't write " + path);
    });
}

std::mutex g_pcmLock;
std::unordered_map<std::string, std::string> g_pcm;

std::unordered_map<std::string, unsigned long long>& versions() {
    static std::unordered_map<std::string, unsigned long long> v;
    return v;
}

bool has_index(const std::string& dir) {
    std::error_code ec;
    return !dir.empty() && std::filesystem::is_regular_file(fs_path(join_path(dir, "index.html")), ec);
}

std::string home() {
#ifdef _WIN32
    const char* h = std::getenv("USERPROFILE");
#else
    const char* h = std::getenv("HOME");
#endif
    return h ? h : "";
}

std::map<std::string, std::string> path_vars() {
    const std::string h = home();
    std::string profile = profile_dir();
    while (!profile.empty() && profile.back() == kPathSep) profile.pop_back();
    const char* tmp = std::getenv("TMPDIR");
    return { { "%profile%", profile },
             { "%music%", join_path(h, "Music") },
             { "%home%", h },
             { "%userprofile%", h },
             { "%desktop%", join_path(h, "Desktop") },
             { "%documents%", join_path(h, "Documents") },
             { "%downloads%", join_path(h, "Downloads") },
             { "%temp%", tmp ? tmp : std::filesystem::temp_directory_path().string() } };
}

Response respond(int status, std::string body = {}, std::string mime = "text/plain") {
    Response r;
    r.status = status;
    r.body = std::move(body);
    r.mime = std::move(mime);
    return r;
}

std::string missing_template_page() {
    const std::string dir = templates_dir();
    return "<!doctype html><meta charset=utf-8><title>foobar2000</title><body style=\"font:14px system-ui;background:#111;color:#ddd;padding:40px\">"
           "<h2>No Web UI template</h2><p>Put a template (a folder with an <code>index.html</code>) in<br><code>" +
           dir + "</code>.</p><p><button id=install style=\"font:inherit;padding:8px 16px\">Install a template from a .zip…</button></p>"
           "<p>(also <b>View › JS Panel › Install Web UI template…</b>; <b>Web UI template…</b> picks among several)</p>"
           "<script>document.getElementById('install').onclick = () => window.fb2k && fb2k.invoke('webui.installTemplate');</script>";
}

constexpr const char* kGfProtocol = "2.6.0";

bool image_name(const std::string& path) {
    const std::string ext = lower(path.substr(path.rfind('.') == std::string::npos ? path.size() : path.rfind('.') + 1));
    return ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || ext == "gif" || ext == "bmp";
}

Pool& art_pool() {
    static Pool* pool = new Pool(Pool::clamp_workers(std::thread::hardware_concurrency(), 2, 6));
    return *pool;
}

void serve_image_file(const std::string& url, std::function<void(Response)> done) {
    const std::string path = local_path(url_query(url)["path"]);
    if (path.empty() || !image_name(path)) return done(respond(403));
    art_pool().post([path, done = std::move(done)] {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(fs_path(path), ec)) return done(respond(404));
        Response r;
        r.body = read_file(path);
        r.mime = sniff_image_mime(r.body);
        r.cache = "max-age=3600";
        done(std::move(r));
    });
}

constexpr long long kArtCacheSeconds = 7 * 24 * 3600;

DiskStore& art_store() {
    static DiskStore store(join_path(join_path(join_path(profile_dir(), "foo_js_panel"), "cache"), "art"), ".art", 3000);
    return store;
}

long long unix_seconds() { return (long long)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

bool cached_art(const std::string& key, Response& r) {
    std::string bytes;
    if (!art_store().read(key, bytes)) return false;
    const std::size_t a = bytes.find('\n'), b = a == std::string::npos ? a : bytes.find('\n', a + 1), c = b == std::string::npos ? b : bytes.find('\n', b + 1);
    if (c == std::string::npos || unix_seconds() - std::atoll(bytes.c_str()) > kArtCacheSeconds) return false;
    r.etag = bytes.substr(a + 1, b - a - 1);
    r.mime = bytes.substr(b + 1, c - b - 1);
    r.body = bytes.substr(c + 1);
    r.cache = "max-age=86400";
    return !r.body.empty();
}

void keep_art(const std::string& key, const Response& r) {
    art_store().write(key, std::to_string(unix_seconds()) + "\n" + r.etag + "\n" + r.mime + "\n" + r.body);
}

void serve_artwork(const std::string& url, const std::string& ifNoneMatch, std::function<void(Response)> done) {
    auto q = url_query(url);
    std::string path = q["path"];
    if (q.count("subsong") && std::atoi(q["subsong"].c_str()) > 0 && path.find("|subsong:") == std::string::npos) path += "|subsong:" + q["subsong"];
    const std::string type = q.count("type") ? lower(q["type"]) : "front";
    const int maxSize = q.count("maxSize") ? std::atoi(q["maxSize"].c_str()) : q.count("size") ? std::atoi(q["size"].c_str()) : 0;
    GUID g = album_art_ids::cover_front;
    if (type == "back" || type == "cover_back") g = album_art_ids::cover_back;
    else if (type == "disc") g = album_art_ids::disc;
    else if (type == "icon") g = album_art_ids::icon;
    else if (type == "artist") g = album_art_ids::artist;
    else if (type != "front" && type != "cover_front") return done(respond(400));
    if (path.empty()) return done(respond(400));
    const bool remote = path.rfind("file://", 0) != 0 && path.find("://") != std::string::npos;
    const std::string key = path + "|" + type + "|" + std::to_string(maxSize);
    art_pool().post([path, g, maxSize, ifNoneMatch, remote, key, done = std::move(done)] {
        Response cached;
        if (remote && cached_art(key, cached)) {
            if (!ifNoneMatch.empty() && ifNoneMatch == cached.etag) {
                cached.status = 304;
                cached.body.clear();
            }
            return done(std::move(cached));
        }
        std::string bytes;
        try {
            metadb_handle_ptr h = handle_from(path);
            if (h.is_valid()) {
                abort_callback_dummy abort;
                metadb_handle_list l;
                l.add_item(h);
                pfc::list_single_ref_t<GUID> ids(g);
                auto data = album_art_manager_v2::get()->open(l, ids, abort)->query(g, abort);
                if (data.is_valid() && data->get_size()) bytes.assign((const char*)data->get_ptr(), data->get_size());
            }
        } catch (...) {
        }
        if (bytes.empty()) return done(respond(404));
        Response r;
        r.mime = sniff_image_mime(bytes);
        r.cache = "max-age=86400";
        char tag[48];
        std::snprintf(tag, sizeof tag, "\"%016llx-%d\"", (unsigned long long)fnv1a(bytes), maxSize);
        r.etag = tag;
        if (!ifNoneMatch.empty() && ifNoneMatch == r.etag) {
            r.status = 304;
            return done(std::move(r));
        }
        r.body = scale_image(bytes, maxSize, r.mime);
        if (remote) keep_art(key, r);
        done(std::move(r));
    });
}

}

std::string native_path(const char* path) {
    if (!path) return {};
    if (std::strncmp(path, "file://", 7) == 0) {
        pfc::string8 native;
        if (filesystem::g_get_native_path(path, native)) return native.c_str();
        return path + 7;
    }
    return path;
}

std::string local_path(const std::string& path) {
    std::string p = path;
    if (p.rfind("file://", 0) == 0) {
        p = percent_decode(p.substr(7));
#ifdef _WIN32
        if (p.size() > 2 && p[0] == '/' && p[2] == ':') p.erase(0, 1);
#endif
    }
    p = expand_path_vars(p, path_vars());
    if (p.rfind("~/", 0) == 0 || p.rfind("~\\", 0) == 0) p = home() + p.substr(1);
#ifdef _WIN32
    std::replace(p.begin(), p.end(), '/', '\\');
#else
    std::replace(p.begin(), p.end(), '\\', '/');
    std::string out;
    for (char c : p)
        if (!(c == '/' && !out.empty() && out.back() == '/')) out += c;
    p = out;
#endif
    return p;
}

std::string fb2k_path(const std::string& path, t_uint32* subsong) {
    std::string p = path;
    if (subsong) *subsong = 0;
    const std::size_t pos = p.rfind("|subsong:");
    if (pos != std::string::npos) {
        if (subsong) *subsong = (t_uint32)std::strtoul(p.c_str() + pos + 9, nullptr, 10);
        p.resize(pos);
    }
    if (p.empty()) return p;
    const std::size_t scheme = p.find("://");
    if (scheme != std::string::npos && scheme > 1 && p.rfind("file://", 0) != 0) return p;
    p = local_path(p);
#ifdef _WIN32
    const bool absolute = (p.size() > 2 && p[1] == ':') || p.rfind("\\\\", 0) == 0;
#else
    const bool absolute = !p.empty() && p[0] == '/';
#endif
    return absolute ? "file://" + p : p;
}

std::string handle_id(const metadb_handle_ptr& h) {
    const std::string p = native_path(h->get_path());
    const t_uint32 s = h->get_subsong_index();
    return s ? p + "|subsong:" + std::to_string(s) : p;
}

metadb_handle_ptr handle_from(const std::string& pathOrHandle) {
    t_uint32 sub = 0;
    const std::string p = fb2k_path(pathOrHandle, &sub);
    if (p.empty()) return nullptr;
    return metadb::get()->handle_create(p.c_str(), sub);
}

std::string handle_ref(const Json& item) {
    if (item.is_string()) return item.as_string();
    if (!item.is_object()) return {};
    const Json& p = item["handle"].is_string() ? item["handle"] : item["path"];
    if (!p.is_string()) return {};
    const long long sub = (long long)item["subsong"].as_number();
    return sub > 0 && p.as_string().find("|subsong:") == std::string::npos ? p.as_string() + "|subsong:" + std::to_string(sub) : p.as_string();
}

metadb_handle_list handles_from(const Json& items) {
    metadb_handle_list out;
    for (const Json& item : items.items()) {
        const std::string ref = handle_ref(item);
        if (ref.empty()) continue;
        if (auto h = handle_from(ref); h.is_valid()) out.add_item(h);
    }
    return out;
}

std::string meta_first(const file_info& info, const char* name) {
    const char* v = info.meta_get(name, 0);
    return v ? v : "";
}

std::vector<std::string> meta_all(const file_info& info, const char* name) {
    std::vector<std::string> out;
    const t_size idx = info.meta_find(name);
    if (idx == pfc_infinite) return out;
    for (t_size i = 0, n = info.meta_enum_value_count(idx); i < n; i++) out.emplace_back(info.meta_enum_value(idx, i));
    return out;
}

std::string joined(const std::vector<std::string>& values, const char* sep) {
    std::string out;
    for (const auto& v : values) {
        if (!out.empty()) out += sep;
        out += v;
    }
    return out;
}

Json strings(const std::vector<std::string>& values) {
    Json a = Json::array();
    for (const auto& v : values) a.push(v);
    return a;
}

bool wants(const Fields& fields, const char* key) { return !fields || fields->count(key); }

Json track_json(const metadb_handle_ptr& h, const Fields& fields) {
    Json t = Json::object();
    if (!h.is_valid()) return t;
    static const std::set<std::string> pathOnly = { "handle", "path", "absolutePath", "subsong", "index", "fileSize" };
    bool infoNeeded = !fields;
    if (fields)
        for (const auto& f : *fields)
            if (!pathOnly.count(f)) infoNeeded = true;
    auto put = [&](const char* key, Json value) {
        if (wants(fields, key)) t.set(key, std::move(value));
    };
    const char* raw = h->get_path();
    const std::string abs = native_path(raw);
    const t_uint32 sub = h->get_subsong_index();
    put("handle", sub ? abs + "|subsong:" + std::to_string(sub) : abs);
    put("path", raw);
    put("absolutePath", abs);
    put("subsong", num(sub));
    metadb_info_container::ptr ic;
    if (infoNeeded && h->get_info_ref(ic)) {
        const file_info& info = ic->info();
        auto infoInt = [&](const char* name) { const char* v = info.info_get(name); return Json(v ? std::atoll(v) : 0LL); };
        const auto artists = meta_all(info, "artist"), albumArtists = meta_all(info, "album artist");
        put("title", meta_first(info, "title"));
        put("artists", strings(artists));
        put("artist", joined(artists));
        put("album", meta_first(info, "album"));
        put("albumArtists", strings(albumArtists));
        put("albumArtist", joined(albumArtists));
        put("genre", joined(meta_all(info, "genre")));
        put("date", meta_first(info, "date"));
        put("trackNumber", std::atoi(meta_first(info, "tracknumber").c_str()));
        put("discNumber", std::atoi(meta_first(info, "discnumber").c_str()));
        const double len = info.get_length();
        put("duration", num(len > 0 ? len : 0.0));
        put("bitrate", infoInt("bitrate"));
        put("sampleRate", infoInt("samplerate"));
        put("channels", infoInt("channels"));
        const char* codec = info.info_get("codec");
        put("codec", codec ? codec : "");
        put("rating", std::clamp(std::atoi(meta_first(info, "rating").c_str()), 0, 5));
    } else if (infoNeeded) {
        std::string title = file_name(abs);
        const std::size_t dot = title.rfind('.');
        if (dot != std::string::npos && dot > 0) title.resize(dot);
        put("title", title);
        for (const char* k : { "artist", "album", "albumArtist", "genre", "date", "codec" }) put(k, "");
        put("artists", Json::array());
        put("albumArtists", Json::array());
        for (const char* k : { "trackNumber", "discNumber", "duration", "bitrate", "sampleRate", "channels", "rating" }) put(k, 0);
    }
    const t_filesize sz = h->get_filesize();
    put("fileSize", sz == filesize_invalid ? Json(-1) : Json((long long)sz));
    return t;
}

Json tracks_json(metadb_handle_list_cref items, const Fields& fields) {
    Json a = Json::array();
    for (t_size i = 0; i < items.get_count(); i++) a.push(track_json(items[i], fields));
    return a;
}

Fields fields_param(const Call& c) {
    const Json& f = c.array("fields");
    if (f.items().empty()) return std::nullopt;
    std::set<std::string> out;
    for (const Json& v : f.items())
        if (v.is_string()) out.insert(v.as_string());
    return out;
}

void add_locations(const Json& paths, std::function<void(metadb_handle_list_cref)> done) {
    pfc::list_t<pfc::string8> urls;
    for (const Json& p : paths.items()) {
        const std::string ref = handle_ref(p);
        if (ref.empty() || ref.size() > 2048) continue;
        urls.add_item(fb2k_path(ref).c_str());
    }
    if (!urls.get_count()) return done(metadb_handle_list());
    pfc::list_t<const char*> ptrs;
    for (t_size i = 0; i < urls.get_count(); i++) ptrs.add_item(urls[i].c_str());
    playlist_incoming_item_filter_v2::get()->process_locations_async(
        ptrs, playlist_incoming_item_filter_v2::op_flag_no_filter | playlist_incoming_item_filter_v2::op_flag_delay_ui, nullptr, nullptr, nullptr,
        process_locations_notify::create([done](metadb_handle_list_cref items) { done(items); }));
}

std::string playlist_guid(t_size index) { return guid_string(playlist_manager_v5::get()->playlist_get_guid(index)); }

t_size find_playlist(const std::string& guid) {
    GUID g;
    if (!parse_guid(guid, g)) return pfc_infinite;
    return playlist_manager_v5::get()->find_playlist_by_guid(g);
}

PlaylistRef resolve_playlist(const Call& c, bool activeWhenOmitted) {
    auto pm = playlist_manager::get();
    const bool hasIdx = c.has("playlist"), hasGuid = c.has("playlistGuid");
    if (hasIdx && hasGuid) fail("INVALID_PARAMS", "playlist and playlistGuid are mutually exclusive");
    t_size idx;
    if (hasGuid) {
        GUID tmp;
        if (!parse_guid(c.str("playlistGuid"), tmp)) fail("INVALID_PARAMS", "invalid playlistGuid");
        idx = find_playlist(c.str("playlistGuid"));
        if (idx == pfc_infinite) fail("NOT_FOUND", "no playlist with that GUID");
    } else if (hasIdx) {
        const long long i = c.integer("playlist", -1);
        if (i < 0 || (t_size)i >= pm->get_playlist_count()) fail("INVALID_INDEX", "no playlist at that index");
        idx = (t_size)i;
    } else {
        if (!activeWhenOmitted) fail("INVALID_PARAMS", "playlist is required");
        idx = pm->get_active_playlist();
        if (idx == pfc_infinite) fail("NO_ACTIVE_ITEM", "there is no active playlist");
    }
    return { idx, playlist_guid(idx) };
}

std::string content_version(t_size playlist) {
    const std::string g = playlist_guid(playlist);
    return g + ":" + std::to_string(versions()[g]);
}

void bump_content_version(t_size playlist) {
    if (playlist >= playlist_manager::get()->get_playlist_count()) return;
    versions()[playlist_guid(playlist)]++;
}

void check_version(const Call& c, t_size playlist) {
    const std::string want = c.str("expectedVersion");
    if (want.empty()) return;
    const std::string cur = content_version(playlist);
    if (want != cur) fail("STALE_TARGET", "content changed (current " + cur + ")");
}

void check_unlocked(t_size pl, t_uint32 op) {
    auto pm = playlist_manager::get();
    if (pm->playlist_lock_is_present(pl) && (pm->playlist_lock_get_filter_mask(pl) & op)) fail("LOCKED", "the playlist is locked");
}

titleformat_object::ptr compile_tf(const std::string& pattern) {
    static std::mutex m;
    static std::unordered_map<std::string, titleformat_object::ptr> cache;
    std::lock_guard<std::mutex> lock(m);
    auto it = cache.find(pattern);
    if (it != cache.end()) return it->second;
    titleformat_object::ptr obj;
    titleformat_compiler::get()->compile_safe(obj, pattern.c_str());
    if (cache.size() > 512) cache.clear();
    cache[pattern] = obj;
    return obj;
}

std::string eval_tf(const metadb_handle_ptr& h, const titleformat_object::ptr& tf) {
    pfc::string8 out;
    if (h.is_valid() && tf.is_valid()) h->format_title(nullptr, out, tf, nullptr);
    return out.c_str();
}

std::string guid_string(const GUID& g) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", (unsigned)g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1],
                  g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return buf;
}

bool parse_guid(const std::string& s, GUID& out) {
    std::string hex;
    for (char c : s) {
        if (c == '{' || c == '}' || c == ' ' || c == '-') continue;
        if (!std::isxdigit((unsigned char)c)) return false;
        hex += c;
    }
    if (hex.size() != 32) return false;
    auto part = [&](std::size_t at, std::size_t n) { return (unsigned long)std::stoul(hex.substr(at, n), nullptr, 16); };
    out.Data1 = (decltype(out.Data1))part(0, 8);
    out.Data2 = (unsigned short)part(8, 4);
    out.Data3 = (unsigned short)part(12, 4);
    for (int i = 0; i < 8; i++) out.Data4[i] = (unsigned char)part(16 + i * 2, 2);
    return true;
}

double now_ms() {
    using namespace std::chrono;
    return (double)duration_cast<microseconds>(system_clock::now().time_since_epoch()).count() / 1000.0;
}

std::string dir_of(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string() : path.substr(0, slash == 0 ? 1 : slash);
}

std::string file_name(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string join_path(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    const char last = dir.back();
    return last == '/' || last == '\\' ? dir + name : dir + kPathSep + name;
}

std::string profile_dir() { return jsp::profile_dir(); }

std::string templates_dir() { return join_path(profile_dir(), "webview-ui"); }

std::string template_root() {
    if (g_rootKnown && !g_root.empty()) return g_root;
    g_rootKnown = true;
    g_root.clear();
    const std::string chosen = script_from_stored(cfg_template.get().c_str());
    if (has_index(chosen)) {
        g_root = chosen;
        return g_root;
    }
    const std::vector<std::string> found = installed_templates();
    if (!found.empty()) g_root = found.front();
    return g_root;
}

std::string chosen_template() { return script_from_stored(cfg_template.get().c_str()); }

std::string template_preview_path(const std::string& dir) {
    return join_path(join_path(join_path(profile_dir(), "foo_js_panel"), "previews"), PrefsModel::preview_cache_name(dir));
}

std::vector<std::string> installed_templates() {
    std::error_code ec;
    std::vector<std::string> found;
    for (auto it = std::filesystem::directory_iterator(fs_path(templates_dir()), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        const std::string name = fs_utf8(it->path().filename());
        if (name.empty() || name[0] == '.') continue;
        const std::string dir = join_path(templates_dir(), name);
        if (has_index(dir)) found.push_back(dir);
    }
    std::sort(found.begin(), found.end());
    return found;
}

std::vector<std::string> reload_windows_for(const std::string& path) {
    std::vector<std::string> ids;
    if (!active() || !is_under(path, template_root())) return ids;
    for (WebWindow* w : windows()) {
        w->reload();
        ids.push_back(w->id);
    }
    g_templateStamp = 0;
    return ids;
}

void set_template(const std::string& dir) {
    cfg_template = stored_script_path(dir).c_str();
    g_rootKnown = false;
    log::note("web", "Web UI template: " + (template_root().empty() ? std::string("none") : template_root()));
    g_templateStamp = 0;
    for (WebWindow* w : windows()) w->reload();
}

void choose_template(std::function<void()> done) {
    FileDialog d;
    d.kind = FileDialog::Kind::Folder;
    d.title = "Web UI template (a folder with an index.html)";
    d.defaultPath = template_root().empty() ? templates_dir() : template_root();
    file_dialog(find_window("main"), d, [done](std::vector<std::string> picked) {
        if (picked.empty()) return;
        if (!has_index(picked.front())) {
            popup_message::g_show(("There is no index.html in " + picked.front()).c_str(), "Web UI");
            return;
        }
        set_template(picked.front());
        if (done) done();
    });
}

void import_template(std::function<void()> done) {
    FileDialog d;
    d.kind = FileDialog::Kind::Open;
    d.title = "Install a Web UI template (.zip)";
    d.extensions = { "zip" };
    file_dialog(find_window("main"), d, [done](std::vector<std::string> picked) {
        if (picked.empty()) return;
        const std::string zip = picked.front();
        const ZipFolder folder = read_zip_folder(read_file(zip), "index.html");
        const std::string name = template_name(zip, folder.prefix);
        std::string error = folder.error;
        if (error.empty()) install_folder(folder.files, templates_dir(), name, error, true);
        if (!error.empty()) {
            log::warn("web", "template install failed: " + error);
            popup_message::g_show(("Couldn't install the template:\n" + error).c_str(), "Web UI (JS Panel)");
            return;
        }
        const std::string dir = join_path(templates_dir(), name);
        log::note("web", "template " + name + " installed from " + file_name(zip) + " (" + std::to_string(folder.files.size()) + " files)");
        set_template(dir);
        if (done) done();
        if (!active())
            popup_message::g_show(("The template \"" + name + "\" is installed in\n" + dir +
                                   "\n\nTo use it, choose \"Web UI (JS Panel)\" as the user interface in Preferences › Display and restart foobar2000.")
                                      .c_str(),
                                  "Web UI (JS Panel)");
    });
}

std::string scale_image(const std::string& bytes, int maxSize, std::string& mime) {
    if (maxSize <= 0 || bytes.empty()) return bytes;
    auto img = pui::gfx::decode_image_memory(bytes.data(), bytes.size());
    if (!img || (img->width() <= maxSize && img->height() <= maxSize)) return bytes;
    const double k = (double)maxSize / std::max(img->width(), img->height());
    auto scaled = pui::gfx::resample_image(*img, std::max(1, (int)(img->width() * k + 0.5)), std::max(1, (int)(img->height() * k + 0.5)));
    pui::gfx::Pixels px;
    if (!scaled || !pui::gfx::image_pixels(*scaled, px)) return bytes;
    mime = "image/png";
    return pui::mcp::png(px.pargb.data(), px.w, px.h);
}

struct PageLoad {
    std::mutex lock;
    double first = 0, slowest = 0, waited = 0;
    int files = 0, unchanged = 0;
    std::size_t bytes = 0;
};

PageLoad& page_load() {
    static PageLoad p;
    return p;
}

double g_hostStarted = 0;

void note_page_file(double asked, std::size_t bytes, bool unchanged) {
    PageLoad& p = page_load();
    std::lock_guard<std::mutex> lock(p.lock);
    if (!p.files || asked < p.first) p.first = asked;
    ++p.files;
    p.unchanged += unchanged;
    p.bytes += bytes;
    p.slowest = std::max(p.slowest, now_ms() - asked);
}

void note_page_wait(double ms) {
    PageLoad& p = page_load();
    std::lock_guard<std::mutex> lock(p.lock);
    p.waited = std::max(p.waited, ms);
}

void page_loaded(const std::string& window) {
    schedule_preview(window);
    PageLoad& p = page_load();
    std::lock_guard<std::mutex> lock(p.lock);
    if (!p.files) return;
    const auto ms = [](double v) { return std::to_string((long long)(v + 0.5)) + " ms"; };
    std::string line = "[" + window + "] page loaded in " + ms(now_ms() - p.first);
    if (g_hostStarted > 0) line += ", " + ms(now_ms() - g_hostStarted) + " after the host started";
    line += ": " + std::to_string(p.files) + " files (" + std::to_string(p.unchanged) + " unchanged), " + std::to_string(p.bytes / 1024) +
            " KB, slowest " + ms(p.slowest);
    if (p.waited > 0) line += ", main thread wait up to " + ms(p.waited);
    log::info("web", line);
    g_hostStarted = 0;
    p.first = p.slowest = p.waited = 0;
    p.files = p.unchanged = 0;
    p.bytes = 0;
}

std::string file_etag(const std::string& file) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(fs_path(file), ec);
    if (ec) return {};
    const auto time = std::filesystem::last_write_time(fs_path(file), ec);
    if (ec) return {};
    char tag[64];
    std::snprintf(tag, sizeof tag, "\"%llx-%llx\"", (unsigned long long)size, (unsigned long long)time.time_since_epoch().count());
    return tag;
}

void serve(const std::string& url, const std::string& ifNoneMatch, std::function<void(Response)> done) {
    if (url.rfind("fb2k://artwork", 0) == 0) return serve_artwork(url, ifNoneMatch, std::move(done));
    const std::string path = url_path(url);
    if (path == "/~art/track") return serve_artwork(url, ifNoneMatch, std::move(done));
    if (path == "/~art/file") return serve_image_file(url, std::move(done));
    if (path.rfind("/__pcm/", 0) == 0) {
        std::string body = take_pcm(path.substr(7));
        Response r;
        r.status = body.empty() ? 404 : 200;
        r.body = std::move(body);
        r.cache = "no-store";
        return done(std::move(r));
    }
    const std::string root = template_root();
    if (root.empty()) {
        if (path == "/" || path == "/index.html") return done(respond(200, missing_template_page(), "text/html; charset=utf-8"));
        return done(respond(404));
    }
    std::string file;
    if (!resolve_page(root, path, file)) return done(respond(403));
    const double asked = now_ms();
    std::thread([file, ifNoneMatch, asked, done = std::move(done)] {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(fs_path(file), ec)) return done(respond(404));
        Response r;
        r.mime = mime_for(file);
        r.etag = file_etag(file);
        if (!r.etag.empty() && r.etag == ifNoneMatch) {
            r.status = 304;
            note_page_file(asked, 0, true);
            return done(std::move(r));
        }
        r.body = read_file(file);
        note_page_file(asked, r.body.size(), false);
        done(std::move(r));
    }).detach();
}

void put_pcm(const std::string& id, std::string bytes) {
    std::lock_guard<std::mutex> lock(g_pcmLock);
    g_pcm[id] = std::move(bytes);
}

std::string take_pcm(const std::string& id) {
    std::lock_guard<std::mutex> lock(g_pcmLock);
    auto it = g_pcm.find(id);
    if (it == g_pcm.end()) return {};
    std::string out = std::move(it->second);
    g_pcm.erase(it);
    return out;
}

bool template_wants_gf() {
    const std::string root = template_root();
    if (root.empty()) return false;
    Json manifest;
    return Json::parse(read_file(join_path(root, "gatefold.json")), manifest) && manifest["requires"].has("foo_gatefold");
}

std::string migrated_marker() { return join_path(join_path(profile_dir(), "foo_js_panel"), "webui-origin-migrated"); }

bool origin_migrated() {
    std::error_code ec;
    return std::filesystem::exists(fs_path(migrated_marker()), ec);
}

void mark_origin_migrated(std::size_t values, const std::string& origin) {
    std::error_code ec;
    std::filesystem::create_directories(fs_path(dir_of(migrated_marker())), ec);
    if (!write_file(migrated_marker(), std::to_string(values) + "\n")) log::warn("web", "can't write " + migrated_marker());
    log::info("web", "moved " + std::to_string(values) + " saved page values from webui://app to " + origin);
}

std::string data_dir() {
    const std::string root = template_root();
    return join_path(join_path(join_path(profile_dir(), "foo_js_panel"), "web-data"), root.empty() ? std::string("none") : file_name(root));
}

Json gf_info(const std::string& window) {
    pfc::string8 version;
    version = core_version_info_v2::get()->get_version_as_text();
    return Json::object()
        .set("host", "JS Panel")
        .set("version", kGfProtocol)
        .set("foobar2000", version.c_str())
        .set("dataDir", "%profile%")
        .set("window", window)
        .set("platform", platform_name())
        .set("capabilities", Json::array().push("rgWrite").push("playlistEdit").push("libraryChanges"));
}

Json gf_track(const metadb_handle_ptr& h, bool wide) {
    Json t = Json::object();
    if (!h.is_valid()) return t;
    t.set("path", h->get_path()).set("subsong", num(h->get_subsong_index()));
    metadb_info_container::ptr ic;
    if (h->get_info_ref(ic)) {
        const file_info& info = ic->info();
        auto infoInt = [&](const char* name) { const char* v = info.info_get(name); return Json(v ? std::atoll(v) : 0LL); };
        t.set("title", meta_first(info, "title"))
            .set("artist", joined(meta_all(info, "artist")))
            .set("album", meta_first(info, "album"))
            .set("albumArtist", joined(meta_all(info, "album artist")))
            .set("date", meta_first(info, "date"))
            .set("genre", joined(meta_all(info, "genre")))
            .set("trackNumber", meta_first(info, "tracknumber"))
            .set("discNumber", meta_first(info, "discnumber"))
            .set("duration", num(std::max(0.0, info.get_length())))
            .set("codec", info.info_get("codec") ? info.info_get("codec") : "")
            .set("bitrate", infoInt("bitrate"))
            .set("sampleRate", infoInt("samplerate"))
            .set("channels", infoInt("channels"))
            .set("isrc", meta_first(info, "isrc"))
            .set("rating", meta_first(info, "rating"));
        if (wide) {
            Json artists = Json::array(), albumArtists = Json::array();
            for (const std::string& a : meta_all(info, "artist")) artists.push(a);
            for (const std::string& a : meta_all(info, "album artist")) albumArtists.push(a);
            t.set("artists", artists).set("albumArtists", albumArtists);
        }
    } else {
        std::string title = file_name(native_path(h->get_path()));
        if (title.rfind('.') != std::string::npos && title.rfind('.') > 0) title.resize(title.rfind('.'));
        t.set("title", title).set("artist", "").set("album", "").set("albumArtist", "").set("duration", 0);
    }
    return t;
}

metadb_handle_ptr gf_handle(const Json& ref) {
    if (ref.is_string()) return handle_from(ref.as_string());
    const std::string path = ref["path"].as_string();
    if (path.empty()) return nullptr;
    t_uint32 sub = 0;
    std::string p = fb2k_path(path, &sub);
    if (ref["subsong"].is_number()) sub = (t_uint32)ref["subsong"].as_number();
    return metadb::get()->handle_create(p.c_str(), sub);
}

metadb_handle_list gf_handles(const Json& refs) {
    metadb_handle_list out;
    for (const Json& r : refs.items())
        if (auto h = gf_handle(r); h.is_valid()) out.add_item(h);
    return out;
}

std::string gf_art_url(const metadb_handle_ptr& h, const std::string& type) {
    if (!h.is_valid()) return {};
    const t_uint32 sub = h->get_subsong_index();
    return "/~art/track?path=" + percent_encode(h->get_path()) + (sub ? "&subsong=" + std::to_string(sub) : std::string()) + "&type=" + type;
}

void start() {
    if (g_started) return;
    g_started = true;
    set_post([](Task t) { fb2k::inMainThread(std::move(t)); });
    set_trace([](const std::string& line) { log::info("web", line); });
    register_all();
    g_rootKnown = false;
    g_hostStarted = now_ms();
    g_tick = fb2k::registerTimer(0.1, [] { playback_tick(); });
    g_watch = fb2k::registerTimer(1.0, [] {
        watch_template();
        save_preview();
    });
    preload_navidrome_library();
    log::info("web", "host started, " + std::to_string(method_names().size()) + " methods, template " +
                         (template_root().empty() ? std::string("none") : template_root()));
}

void stop() {
    if (!g_started) return;
    g_started = false;
    g_tick.release();
    g_watch.release();
    g_previewAt = 0;
    audio_stop();
    power_stop();
    tray_stop();
    menus_stop();
}

namespace {

std::map<long long, std::function<void(Json)>> g_evals;
long long g_evalSeq = 0;

}

void evaluate(WebWindow* w, const std::string& code, bool expression, std::function<void(Json)> done) {
    while (g_evals.size() >= 64) g_evals.erase(g_evals.begin());
    const long long id = ++g_evalSeq;
    g_evals[id] = std::move(done);
    w->run_script(eval_script(id, code, expression));
}

JSP_WEB_API(register_mcp) {
    def("__mcp.result", [](const Call& c) {
        const auto it = g_evals.find(c.integer("id"));
        if (it != g_evals.end()) {
            auto done = std::move(it->second);
            g_evals.erase(it);
            done(c.params());
        }
        return Json();
    });
}

void log_page(const std::string& window, const std::string& level, const std::string& text) {
    console_push(window, level, text);
    const std::string line = "[" + (window.empty() ? std::string("?") : window) + "] " + text;
    if (level == "error") log::warn("web", line);
    else log::info("web", line);
}

}
