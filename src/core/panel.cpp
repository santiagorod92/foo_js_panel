#include "panel.h"
#include "bundled_js.h"
#include "fs_util.h"
#include "http_cache.h"
#include "js_api_util.h"
#include "js_panel_api.h"
#include "log.h"
#include "navidrome_library_api.h"
#include "navidrome_lyrics_api.h"
#include "navidrome_rating_api.h"
#include "packages.h"
#include "panels_ui_api.h"
#include "platform.h"
#include "platform_tracks.h"
#include "sample_script.h"
#include "script_catalog.h"
#include "settings.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <thread>
#include <unordered_set>

#if __has_include("version_generated.h")
#include "version_generated.h"
#endif
#ifndef JSP_VERSION
#define JSP_VERSION "0.0.0-dev"
#endif

namespace jsp {

namespace {

enum PanelCommand { kEdit = 1, kChoose, kReload, kSample, kImportPackage, kExportPackage, kFont, kCopyError, kSamples = 100, kCatalog = 200 };
constexpr int kWatchTimer = 0x7FFF0001;
constexpr int kWatchMs = 1000;

long long modified(const std::string& path) {
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(fs_path(path), ec);
    return ec ? -1 : (long long)t.time_since_epoch().count();
}

std::string label(const std::string& path) { return path.empty() ? std::string("built-in sample") : path; }

struct SdkTrack : Track {
    metadb_handle_ptr h;
    explicit SdkTrack(metadb_handle_ptr handle) : h(std::move(handle)) {}
};

metadb_handle_ptr handle_of(const TrackPtr& t) {
    auto* s = dynamic_cast<SdkTrack*>(t.get());
    return s ? s->h : metadb_handle_ptr();
}

TrackPtr wrap(const metadb_handle_ptr& h) { return h.is_valid() ? std::make_shared<SdkTrack>(h) : nullptr; }

pfc::list_t<metadb_handle_ptr> handles_of(const Tracks& tracks) {
    pfc::list_t<metadb_handle_ptr> out;
    for (const auto& t : tracks)
        if (auto h = handle_of(t); h.is_valid()) out.add_item(h);
    return out;
}

GUID art_guid(int artId) {
    switch (artId) {
    case 1: return album_art_ids::cover_back;
    case 2: return album_art_ids::disc;
    case 3: return album_art_ids::icon;
    case 4: return album_art_ids::artist;
    default: return album_art_ids::cover_front;
    }
}

pui::gfx::ImagePtr decode(const album_art_data::ptr& data) {
    return data.is_valid() && data->size() ? pui::gfx::decode_image_memory(data->data(), data->size()) : nullptr;
}

struct NavidromeLibrary {
    enum class State { Idle, Loading, Ready, Failed } state = State::Idle;
    metadb_handle_list tracks;
    std::unordered_set<const metadb_handle*> members;
    std::vector<std::function<void(metadb_handle_list_cref)>> listeners;
    bool skipLogged = false;
};

NavidromeLibrary& navidrome_library() {
    static NavidromeLibrary lib;
    return lib;
}

struct TrackCollector : navidrome::library_track_sink {
    metadb_handle_list tracks;
    void on_track(const metadb_handle_ptr& track) override { tracks.add_item(track); }
};

navidrome::navidrome_library_api::ptr navidrome_api() {
    service_enum_t<navidrome::navidrome_library_api> e;
    navidrome::navidrome_library_api::ptr api;
    e.next(api);
    return api;
}

struct AlbumCollector : navidrome::library_album_sink, navidrome::library_album_sink_v2 {
    std::vector<LibraryAlbum> albums;
    static std::string s(const char* p) { return p ? p : ""; }
    void on_album(const char* albumId, const char* albumName, const char* artistName, const char* artistId,
                  const char* coverArtId, int year, int songCount) override {
        on_album(albumId, albumName, artistName, artistId, coverArtId, year, songCount, nullptr);
    }
    void on_album(const char* albumId, const char* albumName, const char* artistName, const char* artistId,
                  const char* coverArtId, int year, int songCount, const char* created) override {
        albums.push_back({ s(albumId), s(albumName), s(artistName), s(artistId), s(coverArtId), s(created), year, songCount });
    }
};

Tracks wrap_all(metadb_handle_list_cref items) {
    Tracks out;
    out.reserve(items.get_count());
    for (size_t i = 0; i < items.get_count(); ++i) out.push_back(wrap(items[i]));
    return out;
}

int index_or_none(size_t i) { return i == pfc_infinite ? -1 : (int)i; }

std::string native_dir(const char* path) {
    std::string p = filesystem::g_get_native_path(path).c_str();
    if (!p.empty() && p.back() != kPathSep) p += kPathSep;
    return p;
}

bool register_font_once(const std::string& file) {
    static std::unordered_set<std::string> done;
    if (done.count(file)) return true;
    if (!ui::register_font(file)) return false;
    done.insert(file);
    for (const auto& [family, postscript] : font_aliases(read_file(file))) pui::gfx::register_font_alias(family, postscript);
    pui::gfx::fonts_changed();
    return true;
}

void load_fonts() {
    static std::unordered_set<std::string> seen;
    const std::string dir = native_dir(core_api::pathInProfile("foo_js_panel")) + "fonts";
    std::error_code ec;
    for (std::filesystem::directory_iterator it(fs_path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (ext != ".ttf" && ext != ".otf" && ext != ".ttc") continue;
        const std::string file = (const char*)it->path().u8string().c_str();
        if (!seen.insert(file).second) continue;
        const std::string name = (const char*)it->path().filename().u8string().c_str();
        if (register_font_once(file)) log::info("js", "font loaded: " + name);
        else log::warn("js", "font not loaded: " + name);
    }
}

std::string properties_file(const std::string& key) {
    const unsigned long long h = fnv1a(key);
    char name[40];
    snprintf(name, sizeof name, "%016llx.json", h);
    return native_dir(core_api::pathInProfile("foo_js_panel")) + "properties" + kPathSep + (key.empty() ? std::string("sample.json") : name);
}

std::string strip_accel(const char* s) {
    std::string out;
    for (; *s; ++s)
        if (*s != '&' || s[1] == '&') out += *s;
    return out;
}

bool same_text(const std::string& a, const std::string& b) { return stricmp_utf8(a.c_str(), b.c_str()) == 0; }

std::string main_menu_prefix(GUID parent) {
    struct Group {
        GUID guid, parent;
        std::string name;
    };
    static std::vector<Group> groups;
    if (groups.empty()) {
        for (auto g : mainmenu_group::enumerate()) {
            Group e{ g->get_guid(), g->get_parent(), {} };
            mainmenu_group_popup::ptr popup;
            if (g->service_query_t(popup)) {
                pfc::string8 n;
                popup->get_display_string(n);
                e.name = strip_accel(n.c_str());
            }
            groups.push_back(std::move(e));
        }
    }
    std::string prefix;
    for (int depth = 0; depth < 16 && parent != pfc::guid_null; ++depth) {
        auto it = std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return g.guid == parent; });
        if (it == groups.end()) break;
        if (!it->name.empty()) prefix = it->name + "/" + prefix;
        parent = it->parent;
    }
    return prefix;
}

contextmenu_node* find_context_command(contextmenu_node* node, const std::string& prefix, const std::string& path) {
    if (!node) return nullptr;
    for (size_t i = 0; i < node->get_num_children(); ++i) {
        contextmenu_node* child = node->get_child(i);
        if (!child) continue;
        const std::string name = prefix + strip_accel(child->get_name());
        if (child->get_type() == contextmenu_item_node::type_group) {
            if (auto* hit = find_context_command(child, name + "/", path)) return hit;
        } else if (child->get_type() == contextmenu_item_node::type_command && same_text(name, path)) {
            return child;
        }
    }
    return nullptr;
}

class SdkContextMenu : public MenuSource {
public:
    explicit SdkContextMenu(contextmenu_manager::ptr cm) : m_cm(std::move(cm)) {}
    Menu build(int baseId, int maxId) override {
        m_commands.clear();
        return convert(m_cm->get_root(), baseId, maxId, 0);
    }
    bool execute(int id) override {
        if (id < 0 || id >= (int)m_commands.size()) return false;
        m_commands[(size_t)id]->execute();
        return true;
    }

private:
    Menu convert(contextmenu_node* node, int base, int maxId, int depth) {
        Menu out;
        if (!node || depth > 16) return out;
        for (size_t i = 0; i < node->get_num_children(); ++i) {
            contextmenu_node* c = node->get_child(i);
            if (!c) continue;
            MenuItem m;
            m.text = c->get_name() ? c->get_name() : "";
            const unsigned f = c->get_type() == contextmenu_item_node::type_separator ? 0 : c->get_display_flags();
            m.disabled = (f & (contextmenu_item_node::FLAG_DISABLED | contextmenu_item_node::FLAG_GRAYED)) != 0;
            m.checked = (f & (contextmenu_item_node::FLAG_CHECKED | contextmenu_item_node::FLAG_RADIOCHECKED)) != 0;
            m.radio = (f & contextmenu_item_node::FLAG_RADIOCHECKED) != 0;
            switch (c->get_type()) {
            case contextmenu_item_node::type_separator: m.separator = true; break;
            case contextmenu_item_node::type_group:
                m.submenu = true;
                m.children = convert(c, base, maxId, depth + 1);
                break;
            case contextmenu_item_node::type_command:
                m.id = base + (int)m_commands.size();
                if (maxId >= 0 && m.id > maxId) continue;
                m_commands.push_back(c);
                break;
            }
            out.push_back(std::move(m));
        }
        return out;
    }

    contextmenu_manager::ptr m_cm;
    std::vector<contextmenu_node*> m_commands;
};

class SdkMainMenu : public MenuSource {
public:
    explicit SdkMainMenu(menu_tree_item::ptr root) : m_root(std::move(root)) {}
    Menu build(int baseId, int maxId) override {
        m_commands.clear();
        return convert(m_root, baseId, maxId, 0);
    }
    bool execute(int id) override {
        if (id < 0 || id >= (int)m_commands.size()) return false;
        m_commands[(size_t)id]->execute(nullptr);
        return true;
    }

private:
    Menu convert(const menu_tree_item::ptr& node, int base, int maxId, int depth) {
        Menu out;
        if (node.is_empty() || depth > 16) return out;
        for (size_t i = 0; i < node->childCount(); ++i) {
            menu_tree_item::ptr c = node->childAt(i);
            if (c.is_empty()) continue;
            MenuItem m;
            m.text = c->name() ? c->name() : "";
            const menu_flags_t f = c->flags();
            if (f & menu_flags::defaulthidden) continue;
            m.disabled = (f & menu_flags::disabled) != 0;
            m.checked = (f & (menu_flags::checked | menu_flags::radiochecked)) != 0;
            m.radio = (f & menu_flags::radiochecked) != 0;
            switch (c->type()) {
            case menu_tree_item::itemSeparator: m.separator = true; break;
            case menu_tree_item::itemSubmenu:
                m.submenu = true;
                m.children = convert(c, base, maxId, depth + 1);
                break;
            case menu_tree_item::itemCommand:
                m.id = base + (int)m_commands.size();
                if (maxId >= 0 && m.id > maxId) continue;
                m_commands.push_back(c);
                break;
            }
            out.push_back(std::move(m));
        }
        return out;
    }

    menu_tree_item::ptr m_root;
    std::vector<menu_tree_item::ptr> m_commands;
};

const GUID* main_menu_root(const std::string& name) {
    static const std::pair<const char*, const GUID*> roots[] = {
        { "File", &mainmenu_groups::file },         { "Edit", &mainmenu_groups::edit },
        { "View", &mainmenu_groups::view },         { "Playback", &mainmenu_groups::playback },
        { "Library", &mainmenu_groups::library },   { "Help", &mainmenu_groups::help },
    };
    for (const auto& [n, g] : roots)
        if (stricmp_utf8(n, name.c_str()) == 0) return g;
    return nullptr;
}

constexpr const char* kResponseHeaders[] = {
    "content-type", "content-length", "content-encoding", "content-language", "content-disposition", "date", "last-modified",
    "etag", "expires", "cache-control", "age", "location", "server", "set-cookie", "retry-after", "vary", "link",
    "x-ratelimit-limit", "x-ratelimit-remaining", "x-ratelimit-reset", "access-control-allow-origin",
};

HttpCache& http_cache() {
    static HttpCache cache(fs_utf8(fs_path(profile_dir()) / "foo_js_panel" / "cache" / "http"));
    return cache;
}

double unix_now() { return (double)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

HttpResponse run_http_uncached(const HttpRequest& r, abort_callback& abort) {
    HttpResponse out;
    try {
        const bool post = r.method == "POST";
        http_request::ptr req = http_client::get()->create_request(post ? "POST" : "GET");
        std::string contentType = "application/x-www-form-urlencoded";
        for (const auto& h : r.headers) {
            std::string name = h.substr(0, h.find(':'));
            for (char& ch : name) ch = (char)std::tolower((unsigned char)ch);
            if (name == "content-type" && h.find(':') != std::string::npos) contentType = h.substr(h.find(':') + 1);
            else req->add_header(h.c_str());
        }
        while (!contentType.empty() && contentType.front() == ' ') contentType.erase(0, 1);
        if (post) {
            http_request_post_v2::ptr v2;
            if (req->service_query_t(v2)) v2->set_post_data(r.body.data(), r.body.size(), contentType.c_str());
        }
        file::ptr f = req->run_ex(r.url.c_str(), abort);
        pfc::array_t<uint8_t> data;
        f->read_till_eof(data, abort);
        out.text.assign(reinterpret_cast<const char*>(data.get_ptr()), data.get_size());
        http_reply::ptr reply;
        if (f->service_query_t(reply)) {
            pfc::string8 status;
            reply->get_status(status);
            const char* p = status.c_str();
            while (*p && !(p[0] >= '1' && p[0] <= '5' && p[1] >= '0' && p[1] <= '9' && p[2] >= '0' && p[2] <= '9')) ++p;
            out.status = *p ? atoi(p) : 200;
            pfc::string8 value;
            for (const char* name : kResponseHeaders)
                if (reply->get_http_header_multi(name, value)) out.headers.emplace_back(name, value.c_str());
        } else {
            out.status = 200;
        }
    } catch (const std::exception& e) {
        out.error = e.what();
    }
    return out;
}

HttpResponse run_http(const HttpRequest& r, abort_callback& abort) {
    HttpResponse out;
    if (http_cache().get(r, unix_now(), out)) return out;
    out = run_http_uncached(r, abort);
    http_cache().put(r, out, unix_now());
    return out;
}

std::string samples_dir() {
    return std::string(filesystem::g_get_native_path(core_api::pathInProfile("foo_js_panel")).c_str()) + kPathSep + "samples";
}

std::string written_samples_file() { return samples_dir() + kPathSep + ".written"; }

bool write_sample(const Sample& sample, SampleHashes& written) {
    const std::string path = samples_dir() + kPathSep + sample.file;
    const std::string text = sample_text(sample);
    if (!write_file(path, text)) {
        log::warn("js", "can't write the sample " + path);
        return false;
    }
    written[sample.file] = sample_hash(text);
    return true;
}

void refresh_samples() {
    static bool done = false;
    if (done) return;
    done = true;
    std::error_code ec;
    if (!std::filesystem::exists(fs_path(samples_dir()), ec)) return;
    SampleHashes written = parse_sample_hashes(read_file(written_samples_file()));
    const SampleHashes before = written;
    for (const Sample& sample : samples()) {
        const std::string path = samples_dir() + kPathSep + sample.file;
        if (!std::filesystem::exists(fs_path(path), ec)) continue;
        switch (classify_sample_copy(sample, read_file(path), written)) {
        case SampleCopy::Current: written[sample.file] = sample_hash(sample_text(sample)); break;
        case SampleCopy::Stale:
            if (write_sample(sample, written)) log::info("js", "sample updated to this version: " + label(path));
            break;
        case SampleCopy::Edited: log::info("js", "sample kept, it was edited: " + label(path)); break;
        }
    }
    if (written != before && !write_file(written_samples_file(), format_sample_hashes(written)))
        log::warn("js", "can't write " + label(written_samples_file()));
}

std::string sample_path(const Sample& sample) {
    std::error_code ec;
    std::filesystem::create_directories(fs_path(samples_dir()), ec);
    refresh_samples();
    const std::string path = samples_dir() + kPathSep + sample.file;
    if (std::filesystem::exists(fs_path(path), ec)) return path;
    SampleHashes written = parse_sample_hashes(read_file(written_samples_file()));
    if (!write_sample(sample, written)) return {};
    if (!write_file(written_samples_file(), format_sample_hashes(written))) log::warn("js", "can't write " + label(written_samples_file()));
    return path;
}

std::string new_script_path() {
    const pfc::string8 dir = filesystem::g_get_native_path(core_api::pathInProfile("foo_js_panel"));
    std::error_code ec;
    std::filesystem::create_directories(fs_path(dir.c_str()), ec);
    for (int n = 1; n < 1000; ++n) {
        const std::string path = std::string(dir.c_str()) + kPathSep + "script" + (n > 1 ? "-" + std::to_string(n) : "") + ".js";
        if (!std::filesystem::exists(fs_path(path), ec)) return path;
    }
    return {};
}

}

HttpResponse http_fetch(const HttpRequest& req, abort_callback& abort) { return run_http(req, abort); }

MenuSourcePtr menu_tree_source(menu_tree_item::ptr root) { return std::make_shared<SdkMainMenu>(std::move(root)); }

struct Panel::Callbacks : playlist_callback_impl_base, metadb_io_callback_dynamic_impl_base, ui_selection_callback_impl_base,
                          ui_config_callback_impl {
    Panel& p;
    explicit Callbacks(Panel& panel)
        : playlist_callback_impl_base(flag_on_items_added | flag_on_items_reordered | flag_on_items_removed |
                                      flag_on_items_selection_change | flag_on_item_focus_change | flag_on_item_ensure_visible |
                                      flag_on_playlist_activate | flag_on_playlist_created | flag_on_playlists_reorder |
                                      flag_on_playlists_removed | flag_on_playlist_renamed | flag_on_playback_order_changed |
                                      flag_on_playlist_locked),
          p(panel) {}
    void send(const char* name, std::vector<Arg> args = {}) { p.post(name, std::move(args)); }
    void on_selection_changed(metadb_handle_list_cref) override { send("on_selection_changed"); }
    void ui_colors_changed() override { send("on_colours_changed"); }
    void ui_fonts_changed() override { send("on_font_changed"); }
    void on_items_added(t_size pl, t_size, metadb_handle_list_cref, const bit_array&) override { send("on_playlist_items_added", { (int)pl }); }
    void on_items_reordered(t_size pl, const t_size*, t_size) override { send("on_playlist_items_reordered", { (int)pl }); }
    void on_items_removed(t_size pl, const bit_array&, t_size, t_size count) override { send("on_playlist_items_removed", { (int)pl, (int)count }); }
    void on_items_selection_change(t_size, const bit_array&, const bit_array&) override { send("on_playlist_items_selection_change"); }
    void on_item_focus_change(t_size pl, t_size from, t_size to) override {
        send("on_item_focus_change", { (int)pl, index_or_none(from), index_or_none(to) });
    }
    void on_item_ensure_visible(t_size pl, t_size item) override { send("on_playlist_item_ensure_visible", { (int)pl, (int)item }); }
    void on_playlist_activate(t_size, t_size) override { send("on_playlist_switch"); }
    void on_playlist_created(t_size, const char*, t_size) override { send("on_playlists_changed"); }
    void on_playlists_reorder(const t_size*, t_size) override { send("on_playlists_changed"); }
    void on_playlists_removed(const bit_array&, t_size, t_size) override { send("on_playlists_changed"); }
    void on_playlist_renamed(t_size, const char*, t_size) override { send("on_playlists_changed"); }
    void on_playlist_locked(t_size, bool) override { send("on_playlists_changed"); }
    void on_playback_order_changed(t_size order) override { send("on_playback_order_changed", { (int)order }); }
    void on_changed_sorted(metadb_handle_list_cref items, bool fromhook) override { send("on_metadb_changed", { wrap_all(items), fromhook }); }
};

std::vector<Panel*>& Panel::live() {
    static std::vector<Panel*> panels;
    return panels;
}

std::vector<Panel*> Panel::using_file(const std::string& path) {
    std::vector<Panel*> out;
    for (Panel* p : live()) {
        const auto files = p->source_files();
        if (std::any_of(files.begin(), files.end(), [&](const std::string& f) { return same_file(f, path); })) out.push_back(p);
    }
    return out;
}

std::string Panel::display_name() {
    std::string name = panels_ui_panel_name();
    return name.empty() ? menu_label() : name;
}

std::string Panel::menu_label() const { return m_engine ? m_engine->name() : std::string(); }

std::map<int, MenuCommand> Panel::menu_commands() const { return m_engine ? m_engine->menu_commands() : std::map<int, MenuCommand>(); }

void Panel::broadcast(const char* name, const std::vector<Arg>& args) {
    for (Panel* p : live()) p->post(name, args);
}

void Panel::skin_message(const std::string& name, const std::string& text) {
    for (Panel* p : live())
        p->later([p, name, text]() {
            if (p->m_engine) p->m_engine->skin_message(name, text);
        });
}

void Panel::post(const char* name, std::vector<Arg> args) {
    later([this, name, args = std::move(args)]() { invoke(name, args); });
}

namespace {

class FlagNotify : public config_object_notify {
    struct Watch {
        const GUID* id;
        const char* callback;
    };
    static const Watch* watches() {
        static const Watch w[] = {
            { &standard_config_objects::bool_ui_always_on_top, "on_always_on_top_changed" },
            { &standard_config_objects::bool_playlist_stop_after_current, "on_playlist_stop_after_current_changed" },
            { &standard_config_objects::bool_cursor_follows_playback, "on_cursor_follow_playback_changed" },
            { &standard_config_objects::bool_playback_follows_cursor, "on_playback_follow_cursor_changed" },
        };
        return w;
    }

public:
    t_size get_watched_object_count() override { return 4; }
    GUID get_watched_object(t_size i) override { return *watches()[i].id; }
    void on_watched_object_changed(const service_ptr_t<config_object>& o) override {
        const GUID id = o->get_guid();
        for (t_size i = 0; i < get_watched_object_count(); ++i)
            if (*watches()[i].id == id) Panel::broadcast(watches()[i].callback, { o->get_data_bool_simple(false) });
    }
};
FB2K_SERVICE_FACTORY(FlagNotify);

class DspNotify : public dsp_config_callback {
public:
    void on_core_settings_change(const dsp_chain_config&) override { Panel::broadcast("on_dsp_preset_changed"); }
};
FB2K_SERVICE_FACTORY(DspNotify);

class QueueNotify : public playback_queue_callback {
public:
    void on_changed(t_change_origin origin) override { Panel::broadcast("on_playback_queue_changed", { (int)origin }); }
};
FB2K_SERVICE_FACTORY(QueueNotify);

class SkinNotify : public js_panel::js_panel_notify_api_v2 {
public:
    void notify(const char* name, const char* info) override { Panel::skin_message(name ? name : "", info ? info : ""); }
    void variable_changed(const char* name, const char* value) override {
        Panel::broadcast("on_panelsui_variable_changed", { std::string(name ? name : ""), std::string(value ? value : "") });
    }
    void state_changed(const char* name, const char* value) override {
        const std::string n = name ? name : "", v = value ? value : "";
        if (n == "mini_mode") Panel::broadcast("on_panelsui_mini_mode", { v == "1" });
        else if (n == "zoom") Panel::broadcast("on_panelsui_zoom", { atoi(v.c_str()) });
        else if (jsp::PanelState p; jsp::parse_panel_state(n, v, p))
            Panel::broadcast("on_panelsui_panel_changed", { p.name, p.shown, p.x, p.y, p.w, p.h });
    }
};
FB2K_SERVICE_FACTORY(SkinNotify);

class StateNotify : public initquit, private replaygain_core_settings_notify {
    service_ptr m_output;

    void on_changed(const t_replaygain_config& cfg) override { Panel::broadcast("on_replaygain_mode_changed", { (int)cfg.m_source_mode }); }

public:
    void on_init() override {
        if (auto rg = replaygain_manager_v2::tryGet(); rg.is_valid()) rg->add_notify(this);
        if (auto out = output_manager_v2::tryGet(); out.is_valid())
            m_output = out->addCallback([]() { Panel::broadcast("on_output_device_changed"); });
    }
    void on_quit() override {
        if (auto rg = replaygain_manager_v2::tryGet(); rg.is_valid()) rg->remove_notify(this);
        m_output.release();
    }
};
FB2K_SERVICE_FACTORY(StateNotify);

class JsLock : public playlist_lock {
public:
    explicit JsLock(t_uint32 mask) : m_mask(mask) {}
    size_t index = SIZE_MAX;

    bool query_items_add(t_size, const pfc::list_base_const_t<metadb_handle_ptr>&, const bit_array&) override { return !(m_mask & filter_add); }
    bool query_items_reorder(const t_size*, t_size) override { return !(m_mask & filter_reorder); }
    bool query_items_remove(const bit_array&, bool) override { return !(m_mask & filter_remove); }
    bool query_item_replace(t_size, const metadb_handle_ptr&, const metadb_handle_ptr&) override { return !(m_mask & filter_replace); }
    bool query_playlist_rename(const char*, t_size) override { return !(m_mask & filter_rename); }
    bool query_playlist_remove() override { return !(m_mask & filter_remove_playlist); }
    bool execute_default_action(t_size) override { return false; }
    void on_playlist_index_change(t_size i) override { index = i; }
    void on_playlist_remove() override;
    void get_lock_name(pfc::string_base& out) override { out = "foo_js_panel"; }
    void show_ui() override {}
    t_uint32 get_filter_mask() override { return m_mask; }

private:
    t_uint32 m_mask;
};

std::vector<service_ptr_t<JsLock>>& js_locks() {
    static std::vector<service_ptr_t<JsLock>> locks;
    return locks;
}

void JsLock::on_playlist_remove() {
    auto& l = js_locks();
    l.erase(std::remove_if(l.begin(), l.end(), [this](const service_ptr_t<JsLock>& k) { return k.get_ptr() == this; }), l.end());
}

bool config_bool(const GUID& id) {
    service_ptr_t<config_object> o;
    return config_object::g_find(o, id) && o->get_data_bool_simple(false);
}

void set_config_bool(const GUID& id, bool on) {
    service_ptr_t<config_object> o;
    if (config_object::g_find(o, id)) o->set_data_bool(on);
}

GUID guid_of(const std::string& s) { return pfc::GUID_from_text(s.c_str()); }

std::string text_of(const GUID& g) { return "{" + std::string(pfc::print_guid(g).c_str()) + "}"; }

}

Panel::Panel(Surface& surface, std::string scriptPath, std::function<void(const std::string&)> onScriptChanged)
    : play_callback_impl_base(flag_on_playback_starting | flag_on_playback_new_track | flag_on_playback_stop |
                              flag_on_playback_seek | flag_on_playback_pause | flag_on_playback_edited |
                              flag_on_playback_dynamic_info | flag_on_playback_dynamic_info_track |
                              flag_on_playback_time | flag_on_volume_change),
      m_surface(surface), m_path(std::move(scriptPath)), m_onScriptChanged(std::move(onScriptChanged)) {
    live().push_back(this);
    m_artNotify = now_playing_album_art_notify_manager::get()->add([this](album_art_data::ptr data) { on_now_playing_art(data); });
    m_callbacks = std::make_unique<Callbacks>(*this);
    reload();
}

Panel::~Panel() {
    m_abort->set();
    if (m_artNotify) now_playing_album_art_notify_manager::get()->remove(m_artNotify);
    m_callbacks.reset();
    m_selection.release();
    m_engine.reset();
    auto& l = live();
    l.erase(std::remove(l.begin(), l.end(), this), l.end());
}

std::string Panel::status() const {
    if (!m_engine) return "not loaded";
    if (m_engine->failed()) {
        const std::string& e = m_engine->error();
        return "error: " + e.substr(0, e.find('\n'));
    }
    return "running";
}

PanelInfo Panel::info() const {
    PanelInfo out{ script_path(), status() };
    if (m_engine) {
        out.memoryBytes = m_engine->memory_used();
        out.calls = m_engine->profile();
        out.dialect = m_engine->dialect();
        out.missing = m_engine->missing_api();
    }
    return out;
}

void Panel::set_script(const std::string& path) {
    m_path = path;
    if (m_onScriptChanged) m_onScriptChanged(m_path);
    reload();
}

void Panel::reload() {
    if (m_engine && m_engine->in_modal()) {
        later([this]() { reload(); });
        return;
    }
    m_selection.release();
    m_engine.reset();
    m_surface.set_tooltip({}, false, 0);
    m_tf.clear();
    load_fonts();
    refresh_samples();
    m_engine = std::make_unique<JsEngine>(*this);
    std::string source;
    if (m_path.empty()) source = sample_script();
    else if (!read_text_file(m_path, source)) {
        log::console(log::Level::Warn, "js", "can't read the script " + m_path + ", running the built-in sample");
        source = sample_script();
    }
    const unsigned long long t0 = tick_ms();
    bool ok = false;
    try {
        ok = m_engine->load(source, m_path);
    } catch (const std::exception& e) {
        log::console(log::Level::Error, "js", label(m_path) + " stopped: " + e.what());
        m_engine.reset();
    }
    log::info("js", "loaded " + label(m_path) + " in " + std::to_string(tick_ms() - t0) + " ms" +
                        (ok ? "" : " (failed)"));
    watch_files();
    if (m_w > 0 && m_h > 0) {
        const int w = m_w, h = m_h;
        m_w = m_h = 0;
        resize(w, h);
    }
    m_surface.invalidate();
}

ErrorReport Panel::error_report() const { return m_engine->error_report(m_path.empty() ? "<sample>" : m_path); }

void Panel::paint(pui::gfx::Canvas& canvas) {
    if (!m_engine) return;
    if (!m_engine->failed()) m_engine->paint(canvas);
    if (m_engine->failed()) paint_error(canvas, error_report(), m_errorHover);
}

void Panel::copy_error() {
    if (!m_engine || !m_engine->failed()) return;
    if (ui::copy_to_clipboard(redact_home(error_details(error_report(), JSP_VERSION), ui::home_dir())))
        log::info("js", "script error details copied");
}

void Panel::error_mouse(Mouse kind, int x, int y) {
    const ErrorAction at = kind == Mouse::Leave ? ErrorAction::None : error_action_at(error_report(), m_w, x, y);
    if (at != m_errorHover) {
        m_errorHover = at;
        m_surface.set_cursor(at == ErrorAction::None ? 32512 : 32649);
        repaint();
    }
    if (kind != Mouse::LeftUp) return;
    switch (at) {
    case ErrorAction::Reload: reload(); break;
    case ErrorAction::Copy: copy_error(); break;
    default: edit_script(); break;
    }
}

void Panel::resize(int w, int h) {
    if (w == m_w && h == m_h) return;
    m_w = w;
    m_h = h;
    if (m_engine) m_engine->resize(w, h);
}

void Panel::mouse(Mouse kind, int x, int y, unsigned mask) {
    if (!m_engine) return;
    if (m_engine->failed() && kind != Mouse::RightUp) return error_mouse(kind, x, y);
    const bool handled = m_engine->mouse(kind, x, y, mask);
    if (kind == Mouse::RightUp && !handled) context_menu(x, y);
}

void Panel::wheel(int step, bool horizontal) {
    if (m_engine) m_engine->wheel(step, horizontal);
}

bool Panel::key_down(int vk) { return m_engine && m_engine->key_down(vk); }

bool Panel::key_up(int vk) { return vk > 0 && m_engine && m_engine->invoke("on_key_up", { vk }); }

void Panel::char_input(unsigned codepoint) {
    if (codepoint) invoke("on_char", { (int)codepoint });
}

void Panel::focus(bool focused) {
    m_focused = focused;
    invoke("on_focus", { focused });
}

bool Panel::key_pressed(int vk) { return m_surface.key_pressed(vk); }

void Panel::watch_files() {
    m_watched.clear();
    m_surface.stop_timer(kWatchTimer);
    if (!m_engine || m_path.empty() || !hot_reload()) return;
    for (const std::string& f : m_engine->source_files()) m_watched.emplace_back(f, modified(f));
    m_surface.start_timer(kWatchTimer, kWatchMs);
}

bool Panel::files_changed() {
    for (const auto& [file, stamp] : m_watched)
        if (modified(file) != stamp) {
            log::info("js", "reloading " + label(m_path) + ": " + file + " changed");
            return true;
        }
    return false;
}

void Panel::timer(int id) {
    if (id == kWatchTimer) {
        if (!hot_reload()) m_surface.stop_timer(kWatchTimer);
        else if (m_engine && !m_engine->in_modal() && files_changed()) reload();
        return;
    }
    if (m_engine) m_engine->timer(id);
    else m_surface.stop_timer(id);
}

void Panel::context_menu(int x, int y) {
    Menu items;
    auto add = [&](int id, const char* text) {
        MenuItem m;
        m.id = id;
        m.text = text;
        items.push_back(m);
    };
    if (m_engine && m_engine->failed()) add(kCopyError, "Copy error details");
    add(kEdit, "Edit script…");
    add(kChoose, "Choose script file…");
    add(kReload, "Reload script");
    if (!m_path.empty()) add(kSample, "Use the built-in sample");
    MenuItem gallery;
    gallery.text = "Samples";
    gallery.submenu = true;
    const auto& list = samples();
    for (size_t i = 0; i < list.size(); ++i) {
        MenuItem m;
        m.id = kSamples + (int)i;
        m.text = list[i].name;
        gallery.children.push_back(m);
    }
    items.push_back(gallery);
    MenuItem catalog;
    catalog.text = "Install from the author";
    catalog.submenu = true;
    const auto& known = script_catalog();
    for (size_t i = 0; i < known.size(); ++i) {
        MenuItem m;
        m.id = kCatalog + (int)i;
        for (char c : known[i].name + " (" + known[i].author + ")…") m.text += c == '&' ? std::string("&&") : std::string(1, c);
        m.disabled = m_installing;
        catalog.children.push_back(m);
    }
    items.push_back(catalog);
    add(kFont, panel_font(m_path).empty() ? "Font…" : "Font… (custom)");
    MenuItem separator;
    separator.separator = true;
    items.push_back(separator);
    add(kImportPackage, "Import package…");
    if (m_engine && !m_engine->package_path().empty()) add(kExportPackage, "Export package…");
    const int picked = popup_menu(x, y, items);
    if (picked >= kSamples && picked < kSamples + (int)list.size()) {
        const std::string path = sample_path(list[picked - kSamples]);
        if (!path.empty()) set_script(path);
        return;
    }
    if (picked >= kCatalog && picked < kCatalog + (int)known.size()) return install_from_catalog(known[picked - kCatalog]);
    switch (picked) {
    case kChoose: {
        const std::string path = m_surface.choose_file({ false, "Choose a JS Panel script", "js", "" });
        if (!path.empty()) set_script(path);
        break;
    }
    case kEdit: edit_script(); break;
    case kCopyError: copy_error(); break;
    case kReload: reload(); break;
    case kSample: set_script(std::string()); break;
    case kImportPackage: import_package(); break;
    case kExportPackage: export_package(); break;
    case kFont: choose_font(); break;
    default: break;
    }
}

void Panel::install_from_catalog(const CatalogEntry& e) {
    if (m_installing) return;
    if (m_surface.message_box("Download " + e.name + " by " + e.author + " from github.com/" + e.repo + " (commit " + e.commit.substr(0, 7) +
                                  ") and use it in this panel?\n\nIt's the author's own code: JS Panel runs it as this panel's script. " + e.note,
                              "JS Panel", 0x4 | 0x20) != 6)
        return;
    m_installing = true;
    log::info("js", "downloading " + e.name + " from " + catalog_url(e));
    auto abort = m_abort;
    const std::string profile = profile_path();
    std::thread([this, abort, e, profile]() {
        HttpRequest req;
        req.url = catalog_url(e);
        const HttpResponse got = run_http_uncached(req, *abort);
        CatalogInstall r;
        if (!got.error.empty()) r.error = got.error;
        else if (got.status != 200) r.error = "GitHub answered " + std::to_string(got.status);
#ifdef _WIN32
        else r = install_catalog(e, unpack_catalog_zip(e, got.text, true), profile);
#else
        else r = install_catalog(e, unpack_catalog_zip(e, got.text, false), profile);
#endif
        if (abort->is_aborting()) return;
        fb2k::inMainThread([this, abort, e, r]() {
            if (abort->is_aborting()) return;
            m_installing = false;
            if (!r.error.empty()) {
                log::warn("js", "couldn't install " + e.name + ": " + r.error);
                m_surface.message_box("Couldn't install " + e.name + ":\n" + r.error, "JS Panel", 0x10);
                return;
            }
            log::info("js", e.name + " installed: " + std::to_string(r.files) + " files, " + std::to_string(r.fonts) + " fonts, " + r.script);
            set_script(r.script);
        });
    }).detach();
}

void Panel::choose_font() {
    std::string spec = panel_font(m_path);
    const std::string prompt = "Font this panel's script gets from window.GetFontDUI / GetFontCUI:\n"
                               "Face[, size in px][, bold][, italic][, underline], e.g. Segoe UI, 16\n"
                               "Empty: the layout's or the system's font.";
    for (;;) {
        if (!m_surface.input_box(prompt, "JS Panel font", spec)) return;
        FontOverride f;
        if (trim_spaces(spec).empty()) {
            set_panel_font(m_path, {});
            return;
        }
        if (parse_font_override(spec, f)) {
            set_panel_font(m_path, font_override_text(f));
            return;
        }
        m_surface.message_box("Couldn't read \"" + spec + "\": write a font name, then optionally a size between 4 and 200 px and bold, italic or underline, separated by commas.",
                              "JS Panel", 0x30);
    }
}

void Panel::import_package() {
    const std::string zip = m_surface.choose_file({ false, "Import a Spider Monkey Panel package", "zip", "" });
    if (zip.empty()) return;
    const PackageZip pkg = read_package_zip(read_file(zip));
    const std::string dir = native_dir(core_api::pathInProfile("foo_js_panel")) + "packages" + kPathSep;
    std::error_code ec;
    if (pkg.error.empty() && std::filesystem::exists(fs_path(dir + pkg.id), ec) &&
        m_surface.message_box("The package " + (pkg.name.empty() ? pkg.id : pkg.name) + " is already installed. Replace it?", "JS Panel", 0x4 | 0x20) != 6)
        return;
    std::string error = pkg.error;
    if (error.empty()) install_package(pkg, dir, error);
    if (!error.empty()) {
        log::warn("js", "package import failed: " + error);
        m_surface.message_box("Couldn't import the package:\n" + error, "JS Panel", 0x10);
        return;
    }
    log::info("js", "package " + pkg.id + " installed (" + std::to_string(pkg.files.size()) + " files)");
    const std::string main = dir + pkg.id + kPathSep + "main.js";
    if (std::filesystem::is_regular_file(fs_path(main), ec)) set_script(main);
}

void Panel::export_package() {
    const std::string dir = m_engine ? m_engine->package_path() : std::string();
    if (dir.empty()) return;
    const std::string id = fs_utf8(fs_path(dir).filename());
    const std::string out = m_surface.choose_file({ true, "Export the package", "zip", id + ".zip" });
    if (out.empty()) return;
    std::string zip, error;
    if (zip_package(dir, zip, error) && !write_file(out, zip)) error = "can't write " + out;
    if (!error.empty()) {
        log::warn("js", "package export failed: " + error);
        m_surface.message_box("Couldn't export the package:\n" + error, "JS Panel", 0x10);
        return;
    }
    log::info("js", "package " + id + " exported");
}

std::string Panel::current_source() {
    std::string source;
    if (m_path.empty() || !read_text_file(m_path, source)) source = sample_script();
    if (!source.empty() && source[0] == '\n') source.erase(0, 1);
    return source;
}

std::string Panel::error() const { return m_engine && m_engine->failed() ? m_engine->error() : std::string(); }

std::string Panel::evaluate(const std::string& code) {
    if (!m_engine) return "no script is running";
    const std::string result = m_engine->evaluate(code);
    log::info("js", "[" + label(m_path) + "] console: " + code.substr(0, 300) + " = " + result.substr(0, 300));
    return result;
}

std::vector<std::string> Panel::console_since(unsigned long long& seen) const {
    const unsigned long long first = m_consoleTotal - m_console.size();
    std::vector<std::string> out(m_console.begin() + (std::ptrdiff_t)(std::max(seen, first) - first), m_console.end());
    seen = m_consoleTotal;
    return out;
}

bool Panel::snapshot(pui::gfx::Pixels& out) {
    if (m_w <= 0 || m_h <= 0 || !m_engine) return false;
    out.w = m_w;
    out.h = m_h;
    out.pargb.assign((size_t)m_w * m_h, 0);
    auto canvas = pixels_canvas(out, 1.0);
    if (!canvas) return false;
    return log::guarded("js", "snapshot", [&] { paint(*canvas); });
}

void Panel::edit_script() {
    const std::string main = m_path.empty() ? "<sample>" : m_path;
    const ErrorLocation at = m_engine && m_engine->failed() ? error_location(m_engine->error(), main, m_engine->source_files()) : ErrorLocation{ main, 0 };
    std::string included;
    const bool other = at.file != main && read_text_file(at.file, included);
    const std::string file = other ? at.file : m_path;
    const std::string title = "JS Panel — " + (file.empty() ? std::string("built-in sample (saved as a new file on apply)") : file);
    auto apply = [this, other, file](const std::string& src) {
        if (!other) return apply_source(src);
        if (!write_file(file, src)) return "Couldn't write " + label(file);
        log::info("js", "script saved: " + file);
        reload();
        if (m_engine && m_engine->failed()) return "Applied, the script stopped: " + m_engine->error().substr(0, m_engine->error().find('\n'));
        return std::string("Applied");
    };
    log::info("js", "editor: " + (file.empty() ? std::string("built-in sample") : label(file)) + (at.line ? " at line " + std::to_string(at.line) : std::string()));
    m_surface.open_editor(title, other ? included : current_source(),
                          { apply, [file](const std::string& src) { return check_syntax(src, file.empty() ? "script.js" : file); }, at.line,
                            [this](const std::string& code) { return m_engine ? m_engine->evaluate(code) : std::string("no script is running"); },
                            [this](const std::string& code) { return evaluate(code); },
                            [this]() { return console_since(m_editorSeen); },
                            [this](const std::string& path) { return m_engine ? m_engine->completions(path) : std::vector<std::string>(); } });
}

std::string Panel::bundled_import(const std::string& name) { return std::string(bundled_js(name)); }

void Panel::missing_api(const std::string& name) {
    log::console(log::Level::Warn, "js", (m_path.empty() ? std::string("the built-in sample") : m_path) + " uses " + name +
                                             ", which JS Panel doesn't implement");
}

bool Panel::register_font(const std::string& path) {
    if (!register_font_once(path)) return false;
    log::info("js", "font loaded by a script: " + path);
    return true;
}

void Panel::folder_size(const std::string& path, std::function<void(FolderSize)> done) {
    auto abort = m_abort;
    std::thread([abort, path, done = std::move(done)]() mutable {
        FolderSize r = jsp::folder_size(path);
        if (abort->is_aborting()) return;
        fb2k::inMainThread([abort, r = std::move(r), done = std::move(done)]() {
            if (!abort->is_aborting()) done(r);
        });
    }).detach();
}

bool Panel::os_64bit() { return ui::os_64bit(); }

std::string Panel::jsp3_path() { return native_dir(core_api::pathInProfile("foo_js_panel")) + "jsp3" + kPathSep; }

void Panel::edit_properties(const std::string& json) {
    m_surface.open_editor("JS Panel properties — " + label(m_path), json,
                          { [this](const std::string& text) {
                               const std::string err = check_properties(text);
                               if (!err.empty()) return "Not applied: " + err;
                               m_engine.reset();
                               save_properties(text);
                               reload();
                               return std::string("Applied");
                           },
                            [](const std::string& text) { return check_properties(text); } });
}

std::string Panel::apply_source(const std::string& source) {
    std::string path = m_path;
    if (path.empty()) path = new_script_path();
    if (path.empty() || !write_file(path, source)) return "Couldn't write " + label(path);
    log::info("js", "script saved: " + path);
    if (path != m_path) set_script(path);
    else reload();
    if (m_engine && m_engine->failed()) return "Applied, the script stopped: " + m_engine->error().substr(0, m_engine->error().find('\n'));
    return "Applied";
}

void Panel::repaint() { m_surface.invalidate(); }
void Panel::repaint_rect(const pui::gfx::Rect& r) { m_surface.invalidate_rect(r); }
void Panel::set_timer(int id, int ms) { m_surface.start_timer(id, ms); }
void Panel::kill_timer(int id) { m_surface.stop_timer(id); }

titleformat_object::ptr Panel::compiled(const std::string& expr) {
    auto it = m_tf.find(expr);
    if (it == m_tf.end()) {
        titleformat_object::ptr obj;
        titleformat_compiler::get()->compile_safe(obj, with_fallback_rating(expr).c_str());
        it = m_tf.emplace(expr, obj).first;
    }
    return it->second;
}

std::string Panel::titleformat(const std::string& expr) {
    const titleformat_object::ptr obj = compiled(expr);
    pfc::string8 out;
    auto pc = playback_control::get();
    if (pc->is_playing()) {
        pc->playback_format_title(nullptr, out, obj, nullptr, playback_control::display_level_all);
        return out.c_str();
    }
    metadb_handle_ptr focus;
    if (playlist_manager::get()->activeplaylist_get_focus_item_handle(focus) && focus.is_valid())
        focus->format_title(nullptr, out, obj, nullptr);
    return out.c_str();
}

bool Panel::is_playing() { return playback_control::get()->is_playing(); }
bool Panel::is_paused() { return playback_control::get()->is_paused(); }
double Panel::playback_time() { return playback_control::get()->playback_get_position(); }
double Panel::playback_length() { return playback_control::get()->playback_get_length(); }

void Panel::seek(double t) { playback_control::get()->playback_seek(t); }

void Panel::playback(Playback cmd) {
    auto pc = playback_control::get();
    switch (cmd) {
    case Playback::Random: pc->start(playback_control::track_command_rand); break;
    case Playback::Play: pc->start(); break;
    case Playback::Pause: pc->pause(true); break;
    case Playback::PlayOrPause: pc->play_or_pause(); break;
    case Playback::Stop: pc->stop(); break;
    case Playback::Next: pc->next(); break;
    case Playback::Prev: pc->previous(); break;
    }
}

void Panel::console(const std::string& text) {
    m_console.push_back(text);
    ++m_consoleTotal;
    if (m_console.size() > 200) m_console.erase(m_console.begin());
    const bool err = text.rfind("error: ", 0) == 0;
    log::console(err ? log::Level::Error : log::Level::Info, "js", "[" + label(m_path) + "] " + text);
}

bool Panel::read_text_file(const std::string& path, std::string& out) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(fs_path(path), ec)) return false;
    out = decode_text(read_file(path));
    return true;
}

LibraryState Panel::navidrome_state() {
    auto api = navidrome_api();
    if (api.is_empty()) return LibraryState::Missing;
    return api->is_configured() ? LibraryState::Ready : LibraryState::NotConfigured;
}

void Panel::navidrome_albums(AlbumsDone done) {
    auto api = navidrome_api();
    if (api.is_empty()) {
        done({}, "foo_navidrome isn't installed");
        return;
    }
    if (!api->is_configured()) {
        done({}, "foo_navidrome has no server configured");
        return;
    }
    auto abort = m_abort;
    const std::string who = label(m_path);
    std::thread([api, abort, who, done = std::move(done)]() mutable {
        AlbumCollector sink;
        pfc::string8 err;
        bool ok = false;
        try {
            navidrome::navidrome_library_api_v2::ptr v2;
            if (api->service_query_t(v2)) ok = v2->list_albums_v2(static_cast<navidrome::library_album_sink_v2&>(sink), *abort, err);
            else ok = api->list_albums(static_cast<navidrome::library_album_sink&>(sink), *abort, err);
        } catch (const std::exception& e) {
            err = e.what();
        } catch (...) {
            err = "the Navidrome library request failed";
        }
        if (abort->is_aborting()) return;
        std::string error = ok ? std::string() : std::string(err.is_empty() ? "the Navidrome library request failed" : err.c_str());
        if (!ok) log::warn("navidrome", "[" + who + "] album list failed: " + error);
        else log::info("navidrome", "[" + who + "] album list: " + std::to_string(sink.albums.size()) + " albums");
        auto albums = std::make_shared<std::vector<LibraryAlbum>>(std::move(sink.albums));
        fb2k::inMainThread([abort, albums, error, done = std::move(done)]() {
            if (!abort->is_aborting()) done(std::move(*albums), error);
        });
    }).detach();
}

void Panel::navidrome_play(bool artist, const std::string& id, bool replace, bool play) {
    auto api = navidrome_api();
    if (api.is_empty()) {
        console("navidrome: foo_navidrome isn't installed");
        return;
    }
    if (artist) api->play_artist(id.c_str(), replace, play);
    else api->play_album(id.c_str(), replace, play);
}

void Panel::navidrome_artist_info(const std::string& name, ArtistInfoDone done) {
    auto api = navidrome_api();
    navidrome::navidrome_library_api_v3::ptr v3;
    if (api.is_empty() || !api->service_query_t(v3)) {
        done({}, api.is_empty() ? "foo_navidrome isn't installed" : "this foo_navidrome has no artist info; update it");
        return;
    }
    auto abort = m_abort;
    const std::string who = label(m_path);
    std::thread([v3, abort, who, name, done = std::move(done)]() mutable {
        struct Sink : navidrome::artist_info_sink {
            ArtistInfo info;
            void on_artist_info(const char* id, const char* bio, const char* image, const char* lastfm) override {
                info = { id ? id : "", bio ? bio : "", image ? image : "", lastfm ? lastfm : "" };
            }
        } sink;
        pfc::string8 err;
        bool ok = false;
        try {
            ok = v3->artist_info(name.c_str(), sink, *abort, err);
        } catch (const std::exception& e) {
            err = e.what();
        } catch (...) {
            err = "the Navidrome artist request failed";
        }
        if (abort->is_aborting()) return;
        const std::string error = ok ? std::string() : std::string(err.is_empty() ? "the Navidrome artist request failed" : err.c_str());
        log::info("navidrome", "[" + who + "] artist info for \"" + name + "\": " + (ok ? (sink.info.imageUrl.empty() ? "no image" : "image") : error));
        auto info = std::make_shared<ArtistInfo>(std::move(sink.info));
        fb2k::inMainThread([abort, info, error, done = std::move(done)]() {
            if (!abort->is_aborting()) done(std::move(*info), error);
        });
    }).detach();
}

void Panel::navidrome_search(const std::string& query, SearchDone done) {
    auto api = navidrome_api();
    navidrome::navidrome_library_api_v4::ptr v4;
    if (api.is_empty() || !api->service_query_t(v4)) {
        done({}, api.is_empty() ? "foo_navidrome isn't installed" : "this foo_navidrome has no search; update it");
        return;
    }
    auto abort = m_abort;
    const std::string who = label(m_path);
    std::thread([v4, abort, who, query, done = std::move(done)]() mutable {
        struct Sink : navidrome::library_search_sink {
            SearchResult result;
            metadb_handle_list tracks;
            void on_artist(const char* id, const char* name, const char* cover, int albums) override {
                result.artists.push_back({ id ? id : "", name ? name : "", cover ? cover : "", albums, 0 });
            }
            void on_album(const char* id, const char* name, const char* artist, const char* artistId, const char* cover, int year,
                          int songs, const char* created) override {
                result.albums.push_back({ id ? id : "", name ? name : "", artist ? artist : "", artistId ? artistId : "", cover ? cover : "",
                                          created ? created : "", year, songs });
            }
            void on_track(const metadb_handle_ptr& track) override { tracks.add_item(track); }
        };
        auto sink = std::make_shared<Sink>();
        pfc::string8 err;
        bool ok = false;
        try {
            ok = v4->search(query.c_str(), *sink, *abort, err);
        } catch (const std::exception& e) {
            err = e.what();
        } catch (...) {
            err = "the Navidrome search failed";
        }
        if (abort->is_aborting()) return;
        const std::string error = ok ? std::string() : std::string(err.is_empty() ? "the Navidrome search failed" : err.c_str());
        log::info("navidrome", "[" + who + "] search \"" + query + "\": " +
                                   (ok ? std::to_string(sink->result.artists.size()) + " artists, " + std::to_string(sink->result.albums.size()) +
                                             " albums, " + std::to_string(sink->tracks.get_count()) + " tracks"
                                       : error));
        fb2k::inMainThread([abort, sink, error, done = std::move(done)]() {
            if (abort->is_aborting()) return;
            sink->result.tracks = wrap_all(sink->tracks);
            done(std::move(sink->result), error);
        });
    }).detach();
}

void Panel::navidrome_lyrics(const TrackPtr& t, LyricsDone done) {
    service_enum_t<navidrome::navidrome_lyrics_api> e;
    navidrome::navidrome_lyrics_api::ptr api;
    if (!e.next(api)) {
        done({}, navidrome_api().is_empty() ? "foo_navidrome isn't installed" : "this foo_navidrome has no lyrics; update it");
        return;
    }
    const metadb_handle_ptr h = handle_of(t);
    if (h.is_empty() || !api->is_navidrome_track(h)) {
        done({}, "");
        return;
    }
    auto abort = m_abort;
    const std::string who = label(m_path);
    std::thread([api, h, abort, who, done = std::move(done)]() mutable {
        struct Sink : navidrome::lyrics_sink {
            LyricsResult result;
            void on_begin(bool synced, unsigned count) override { result.synced = synced; result.lines.reserve(count); }
            void on_line(int startMs, const char* text) override { result.lines.emplace_back(startMs, text ? text : ""); }
        } sink;
        pfc::string8 err;
        bool ok = false;
        try {
            ok = api->get_lyrics(h, sink, *abort, err);
        } catch (const std::exception& ex) {
            err = ex.what();
        } catch (...) {
            err = "the Navidrome lyrics request failed";
        }
        if (abort->is_aborting()) return;
        sink.result.found = ok && !sink.result.lines.empty();
        const std::string error = ok || err.is_empty() ? std::string() : std::string(err.c_str());
        log::info("navidrome", "[" + who + "] lyrics: " + (error.empty() ? (sink.result.found ? std::to_string(sink.result.lines.size()) + (sink.result.synced ? " synced lines" : " lines") : std::string("none")) : error));
        auto result = std::make_shared<LyricsResult>(std::move(sink.result));
        fb2k::inMainThread([abort, result, error, done = std::move(done)]() {
            if (!abort->is_aborting()) done(std::move(*result), error);
        });
    }).detach();
}

WaveformCache& waveform_cache() {
    static WaveformCache cache(fs_utf8(fs_path(profile_dir()) / "foo_js_panel" / "cache" / "waveforms"));
    return cache;
}

std::string waveform_key(const metadb_handle_ptr& h, int points, double start, double duration) {
    const t_filestats st = h->get_filestats();
    char tail[160];
    std::snprintf(tail, sizeof tail, "|%u|%llu|%llu|%d|%.3f|%.3f", h->get_subsong_index(), (unsigned long long)st.m_size,
                  (unsigned long long)st.m_timestamp, points, start, duration);
    return std::string(h->get_path()) + tail;
}

void Panel::waveform(const TrackPtr& t, const WaveformRequest& req, WaveformProgress progress, WaveformDone done) {
    const metadb_handle_ptr h = handle_of(t);
    if (h.is_empty()) return done({}, "not a track");
    const std::string key = waveform_key(h, req.points, req.start, req.duration);
    auto hit = std::make_shared<CachedWaveform>();
    if (waveform_cache().get(key, *hit)) {
        auto abort = m_abort;
        fb2k::inMainThread([abort, hit, done = std::move(done)]() {
            if (!abort->is_aborting()) done(std::move(hit->wave), "");
        });
        return;
    }
    const double length = h->get_length();
    if (req.duration <= 0 && !(length > 0)) return done({}, "the track's length is unknown, so a duration is needed");
    if (length > 0 && req.start >= length) return done(WaveformBuilder(req.points, 0).finish(), "");
    const double span = length > 0 ? (req.duration > 0 ? std::min(req.duration, length - req.start) : length - req.start) : req.duration;
    const std::string path = h->get_path();
    const t_uint32 subsong = h->get_subsong_index();
    const int points = req.points;
    const double start = req.start;
    auto abort = m_abort;
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    const std::string who = label(m_path);
    std::thread([path, subsong, span, start, points, key, abort, cancelled, who, progress = std::move(progress), done = std::move(done)]() mutable {
        WaveformBuilder builder(points, span);
        std::string error;
        unsigned lastRate = 0, lastChannels = 0;
        try {
            input_decoder::ptr decoder;
            input_entry::g_open_for_decoding(decoder, nullptr, path.c_str(), *abort);
            decoder->initialize(subsong, input_flag_simpledecode, *abort);
            double skip = start;
            if (start > 0 && decoder->can_seek()) {
                decoder->seek(start, *abort);
                skip = 0;
            }
            audio_chunk_impl chunk;
            std::vector<float> samples;
            std::uint64_t limit = 0, skipFrames = 0, taken = 0;
            int sent = 0;
            auto last = std::chrono::steady_clock::now();
            while (!*cancelled && decoder->run(chunk, *abort)) {
                const unsigned channels = chunk.get_channels(), rate = chunk.get_sample_rate();
                const std::size_t frames = chunk.get_sample_count();
                lastRate = rate;
                lastChannels = channels;
                if (!limit) {
                    limit = std::max<std::uint64_t>(1, (std::uint64_t)std::llround(span * rate));
                    skipFrames = (std::uint64_t)std::llround(skip * rate);
                }
                const std::size_t dropped = (std::size_t)std::min<std::uint64_t>(frames, skipFrames);
                skipFrames -= dropped;
                const std::size_t used = (std::size_t)std::min<std::uint64_t>(frames - dropped, limit - taken);
                const audio_sample* data = chunk.get_data() + dropped * channels;
                samples.assign(data, data + used * channels);
                builder.add(samples.data(), used, channels, rate);
                taken += used;
                if (progress) {
                    const int ready = builder.completed();
                    const auto now = std::chrono::steady_clock::now();
                    if (ready > sent && (ready == points || now - last >= std::chrono::milliseconds(100))) {
                        auto part = std::make_shared<Waveform>(builder.range(sent, ready));
                        fb2k::inMainThread([abort, cancelled, progress, part, from = sent]() {
                            if (!abort->is_aborting() && !*cancelled && !progress(*part, from)) *cancelled = true;
                        });
                        sent = ready;
                        last = now;
                    }
                }
                if (taken >= limit) break;
            }
        } catch (const exception_aborted&) {
            return;
        } catch (const std::exception& ex) {
            error = ex.what();
        }
        if (abort->is_aborting()) return;
        if (!error.empty()) log::warn("js", "[" + who + "] waveform: " + error);
        auto result = std::make_shared<Waveform>(error.empty() ? builder.finish() : Waveform());
        if (error.empty() && !*cancelled) waveform_cache().put(key, CachedWaveform{ *result, span, lastRate, lastChannels });
        fb2k::inMainThread([abort, cancelled, result, error, done = std::move(done)]() {
            if (abort->is_aborting()) return;
            if (*cancelled) done({}, "cancelled");
            else done(std::move(*result), error);
        });
    }).detach();
}

TrackPtr Panel::now_playing() {
    metadb_handle_ptr h;
    return playback_control::get()->get_now_playing(h) ? wrap(h) : nullptr;
}

static bool media_library_has_navidrome() {
    struct Finder : library_manager::enum_callback {
        bool found = false;
        bool on_item(const metadb_handle_ptr& h) override {
            found = std::strncmp(h->get_path(), "navidrome://", 12) == 0;
            return !found;
        }
    } finder;
    library_manager::get()->enum_items(finder);
    return finder.found;
}

static bool media_library_ready() {
    library_manager_v4::ptr v4;
    return !library_manager::get()->cast(v4) || v4->is_initialized();
}

static void load_navidrome_library() {
    NavidromeLibrary& lib = navidrome_library();
    if (lib.state != NavidromeLibrary::State::Idle || !navidrome_in_library() || !media_library_ready()) return;
    if (media_library_has_navidrome()) {
        if (!lib.skipLogged) log::info("navidrome", "the media library already has a Navidrome folder, fb.GetLibraryItems() adds nothing more");
        lib.skipLogged = true;
        return;
    }
    auto api = navidrome_api();
    navidrome::navidrome_library_api_v3::ptr v3;
    if (api.is_empty() || !api->service_query_t(v3) || !v3->is_configured()) return;
    lib.state = NavidromeLibrary::State::Loading;
    log::info("navidrome", "loading the Navidrome library for fb.GetLibraryItems()");
    std::thread([v3]() {
        TrackCollector sink;
        pfc::string8 err;
        bool ok = false;
        try {
            ok = v3->list_tracks(sink, fb2k::noAbort, err);
        } catch (const std::exception& e) {
            err = e.what();
        }
        auto tracks = std::make_shared<metadb_handle_list>(std::move(sink.tracks));
        const std::string error = ok ? std::string() : std::string(err.c_str());
        fb2k::inMainThread([tracks, error]() {
            NavidromeLibrary& lib = navidrome_library();
            if (!error.empty()) {
                lib.state = NavidromeLibrary::State::Failed;
                log::warn("navidrome", "the Navidrome library couldn't be loaded: " + error);
                return;
            }
            lib.tracks = *tracks;
            for (size_t i = 0; i < lib.tracks.get_count(); ++i) lib.members.insert(lib.tracks[i].get_ptr());
            lib.state = NavidromeLibrary::State::Ready;
            log::info("navidrome", "Navidrome library: " + std::to_string(lib.tracks.get_count()) + " tracks");
            if (media_library_has_navidrome()) {
                log::info("navidrome", "the media library has a Navidrome folder now, the server tracks are not announced");
                return;
            }
            for (Panel* p : Panel::live()) p->library_event(JsEngine::LibraryChange::Added, lib.tracks);
            for (const auto& fn : lib.listeners) fn(lib.tracks);
        });
    }).detach();
}

metadb_handle_list navidrome_library_items() {
    load_navidrome_library();
    const NavidromeLibrary& lib = navidrome_library();
    if (lib.state != NavidromeLibrary::State::Ready || media_library_has_navidrome()) return metadb_handle_list();
    return lib.tracks;
}

bool in_navidrome_library(const metadb_handle_ptr& h) { return h.is_valid() && navidrome_library().members.count(h.get_ptr()) > 0; }

void on_navidrome_library(std::function<void(metadb_handle_list_cref)> fn) { navidrome_library().listeners.push_back(std::move(fn)); }

void preload_navidrome_library() { load_navidrome_library(); }

Tracks Panel::library_items() {
    pfc::list_t<metadb_handle_ptr> all;
    library_manager::get()->get_all_items(all);
    const metadb_handle_list remote = navidrome_library_items();
    Tracks out;
    out.reserve(all.get_count() + remote.get_count());
    for (size_t i = 0; i < all.get_count(); ++i) out.push_back(wrap(all[i]));
    for (size_t i = 0; i < remote.get_count(); ++i) out.push_back(wrap(remote[i]));
    return out;
}

std::string Panel::track_path(const TrackPtr& t) {
    auto h = handle_of(t);
    return h.is_valid() ? std::string(h->get_path()) : std::string();
}

std::string Panel::track_display_path(const TrackPtr& t) {
    auto h = handle_of(t);
    return h.is_valid() ? std::string(file_path_display(h->get_path()).get_ptr()) : std::string();
}

bool Panel::same_track(const TrackPtr& a, const TrackPtr& b) {
    auto x = handle_of(a), y = handle_of(b);
    return x.is_valid() && x == y;
}

std::vector<std::string> Panel::format_tracks(const std::string& expr, const Tracks& tracks) {
    const titleformat_object::ptr obj = compiled(expr);
    std::vector<std::string> out;
    out.reserve(tracks.size());
    pfc::string8 s;
    for (const auto& t : tracks) {
        auto h = handle_of(t);
        s.reset();
        if (h.is_valid() && obj.is_valid()) h->format_title(nullptr, s, obj, nullptr);
        out.emplace_back(s.c_str());
    }
    return out;
}

void Panel::on_now_playing_art(album_art_data::ptr data) {
    if (m_artWaiting.empty()) return;
    auto waiting = std::move(m_artWaiting);
    m_artWaiting.clear();
    auto np = now_playing();
    const auto img = decode(data);
    for (auto& w : waiting) {
        if (!*w.done) continue;
        if (np && same_track(np, w.track)) {
            auto done = std::move(*w.done);
            *w.done = nullptr;
            done(img, std::string());
        } else {
            m_artWaiting.push_back(std::move(w));
        }
    }
}

namespace {

std::string art_path(album_art_extractor_instance_v2::ptr extractor, const GUID& id, abort_callback& abort) {
    try {
        auto paths = extractor->query_paths(id, abort);
        if (paths.is_valid() && paths->get_count() > 0) return file_path_display(paths->get_path(0)).get_ptr();
    } catch (...) {
    }
    return {};
}

}

void Panel::album_art(const TrackPtr& t, int artId, ArtDone doneIn) {
    auto h = handle_of(t);
    auto done = std::make_shared<ArtDone>(std::move(doneIn));
    if (!h.is_valid()) {
        (*done)(nullptr, std::string());
        return;
    }
    auto np = now_playing();
    const bool nowPlaying = artId == 0 && np && same_track(np, t);
    if (nowPlaying) {
        if (auto img = decode(now_playing_album_art_notify_manager::get()->current())) {
            auto abort = m_abort;
            fb2k::inMainThread([abort, done, img]() {
                if (!abort->is_aborting() && *done) {
                    auto d = std::move(*done);
                    *done = nullptr;
                    d(img, std::string());
                }
            });
            return;
        }
        m_artWaiting.push_back({ t, artId, done });
    }
    auto abort = m_abort;
    const GUID id = art_guid(artId);
    std::thread([h, id, abort, done, nowPlaying]() {
        pui::gfx::ImagePtr img;
        std::string path;
        try {
            pfc::list_t<GUID> ids;
            ids.add_item(id);
            auto extractor = album_art_manager_v2::get()->open(pfc::list_single_ref_t<metadb_handle_ptr>(h), ids, *abort);
            img = decode(extractor->query(id, *abort));
            if (img) path = art_path(extractor, id, *abort);
        } catch (...) {
        }
        if (abort->is_aborting()) return;
        fb2k::inMainThread([abort, done, img, path, nowPlaying]() {
            if (abort->is_aborting() || !*done) return;
            if (!img && nowPlaying) return;
            auto d = std::move(*done);
            *done = nullptr;
            d(img, path);
        });
    }).detach();
}

pui::gfx::ImagePtr Panel::load_image(const std::string& path) { return pui::gfx::decode_image_file(path); }

bool Panel::image_pixels(const pui::gfx::Image& img, pui::gfx::Pixels& out) { return pui::gfx::image_pixels(img, out); }
pui::gfx::ImagePtr Panel::image_from_pixels(const pui::gfx::Pixels& px) { return pui::gfx::image_from_pixels(px); }
std::unique_ptr<pui::gfx::Canvas> Panel::pixels_canvas(pui::gfx::Pixels& px, double scale) { return pui::gfx::pixels_canvas(px, scale); }

bool Panel::save_png(const pui::gfx::Image& img, const std::string& path) {
    return pui::gfx::encode_png_file(img, path, std::max(1, img.width()));
}

pui::gfx::ImagePtr Panel::album_art_sync(const TrackPtr& t, int artId, std::string& path) {
    auto h = handle_of(t);
    if (!h.is_valid()) return nullptr;
    path.clear();
    auto np = now_playing();
    if (artId == 0 && np && same_track(np, t))
        if (auto img = decode(now_playing_album_art_notify_manager::get()->current())) return img;
    try {
        pfc::list_t<GUID> ids;
        ids.add_item(art_guid(artId));
        auto extractor = album_art_manager_v2::get()->open(pfc::list_single_ref_t<metadb_handle_ptr>(h), ids, *m_abort);
        auto img = decode(extractor->query(art_guid(artId), *m_abort));
        if (img) path = art_path(extractor, art_guid(artId), *m_abort);
        return img;
    } catch (...) {
        return nullptr;
    }
}

void Panel::http_request(const HttpRequest& req, HttpDone done) {
    auto abort = m_abort;
    const std::string who = label(m_path);
    std::thread([abort, req, who, done = std::move(done)]() mutable {
        HttpResponse r = run_http(req, *abort);
        if (abort->is_aborting()) return;
        if (!r.error.empty()) log::info("js", "[" + who + "] http " + req.method + " failed: " + r.error);
        fb2k::inMainThread([abort, r, done = std::move(done)]() {
            if (!abort->is_aborting()) done(r);
        });
    }).detach();
}

HttpResponse Panel::http_request_sync(const HttpRequest& req) { return run_http(req, *m_abort); }

bool Panel::shell_run(const std::string& command) { return ui::shell_run(command); }

std::string Panel::map_chinese(const std::string& text, bool traditional) { return ui::map_chinese(text, traditional); }

bool Panel::move_to_trash(const std::string& path) { return ui::move_to_trash(path); }

int Panel::system_metric(int index) { return ui::system_metric(index); }

int Panel::selection_type() {
    const GUID* kinds[] = { &contextmenu_item::caller_undefined, &contextmenu_item::caller_active_playlist_selection,
                            &contextmenu_item::caller_active_playlist, &contextmenu_item::caller_playlist_manager,
                            &contextmenu_item::caller_now_playing, &contextmenu_item::caller_keyboard_shortcut_list,
                            &contextmenu_item::caller_media_library_viewer };
    ui_selection_manager_v2::ptr m;
    if (!ui_selection_manager_v2::tryGet(m)) return 0;
    const GUID type = m->get_selection_type(0);
    for (int i = 0; i < (int)std::size(kinds); ++i)
        if (type == *kinds[i]) return i;
    return 0;
}

pui::gfx::ImagePtr Panel::album_art_stub(int artId) {
    try {
        auto extractor = album_art_manager_v2::get()->open_stub(*m_abort);
        return decode(extractor->query(art_guid(artId), *m_abort));
    } catch (...) {
        return nullptr;
    }
}
std::string Panel::clipboard_text() { return ui::clipboard_text(); }
bool Panel::set_clipboard_text(const std::string& text) { return ui::copy_to_clipboard(text); }
void Panel::ui_selection(SelectionMode mode, const Tracks& tracks) {
    if (mode == SelectionMode::Released) {
        m_selection.release();
        return;
    }
    if (m_selection.is_empty()) m_selection = ui_selection_manager::get()->acquire();
    switch (mode) {
    case SelectionMode::Tracks: m_selection->set_selection(handles_of(tracks)); break;
    case SelectionMode::PlaylistSelection: m_selection->set_playlist_selection_tracking(); break;
    case SelectionMode::Playlist: m_selection->set_playlist_tracking(); break;
    case SelectionMode::Released: break;
    }
}

bool Panel::update_tags(const Tracks& tracks, const std::vector<TagSet>& sets) {
    navidrome::navidrome_rating_api::ptr rating;
    {
        service_enum_t<navidrome::navidrome_rating_api> e;
        e.next(rating);
    }
    metadb_handle_list local;
    pfc::list_t<file_info_impl> infos;
    for (size_t i = 0; i < tracks.size() && i < sets.size(); ++i) {
        auto h = handle_of(tracks[i]);
        if (!h.is_valid()) continue;
        if (rating.is_valid() && rating->is_navidrome_track(h)) {
            for (const auto& [key, values] : sets[i])
                if (stricmp_utf8(key.c_str(), "rating") == 0) rating->set_rating_async(h, values.empty() ? 0 : atoi(values.front().c_str()));
            continue;
        }
        file_info_impl info;
        if (!h->get_info(info)) continue;
        for (const auto& [key, values] : sets[i]) {
            info.meta_remove_field(key.c_str());
            for (const auto& v : values) info.meta_add(key.c_str(), v.c_str());
        }
        local.add_item(h);
        infos.add_item(info);
    }
    if (local.get_count() == 0) return true;
    pfc::list_t<const file_info*> ptrs;
    for (size_t i = 0; i < infos.get_count(); ++i) ptrs.add_item(&infos[i]);
    metadb_io_v2::get()->update_info_async_simple(local, ptrs, core_api::get_main_window(), metadb_io_v2::op_flag_delay_ui, nullptr);
    return true;
}

namespace {

panels_ui::panels_ui_api::ptr panels_ui_service() {
    service_enum_t<panels_ui::panels_ui_api> e;
    panels_ui::panels_ui_api::ptr api;
    e.next(api);
    return api;
}

panels_ui::panels_ui_api_v2::ptr panels_ui_service_v2() {
    panels_ui::panels_ui_api_v2::ptr v2;
    if (auto api = panels_ui_service(); api.is_valid()) api->service_query_t(v2);
    return v2;
}

}

bool Panel::panels_ui_available() {
    auto api = panels_ui_service();
    return api.is_valid() && api->is_active();
}

bool Panel::panels_ui_variable(const std::string& name, std::string& out) {
    auto api = panels_ui_service();
    pfc::string8 v;
    if (api.is_empty() || !api->get_variable(name.c_str(), v)) return false;
    out = v.c_str();
    return true;
}

void Panel::set_panels_ui_variable(const std::string& name, const std::string& value) {
    if (auto api = panels_ui_service(); api.is_valid()) api->set_variable(name.c_str(), value.c_str());
}

bool Panel::panels_ui_action(const std::string& action) {
    auto api = panels_ui_service();
    return api.is_valid() && api->run_action(action.c_str());
}

bool Panel::panels_ui_eval(const std::string& expr, std::string& out) {
    auto v2 = panels_ui_service_v2();
    pfc::string8 text;
    if (v2.is_empty() || !v2->eval(expr.c_str(), text)) return false;
    out = text.c_str();
    return true;
}

bool Panel::panels_ui_value(const std::string& name, std::string& out) {
    auto v2 = panels_ui_service_v2();
    pfc::string8 v;
    if (v2.is_empty() || !v2->get_value(name.c_str(), v)) return false;
    out = v.c_str();
    return true;
}

void Panel::set_panels_ui_value(const std::string& name, const std::string& value) {
    if (auto v2 = panels_ui_service_v2(); v2.is_valid()) v2->set_value(name.c_str(), value.c_str());
}

std::string Panel::panels_ui_panel_name() {
    if (!m_puiName.empty()) return m_puiName;
    m_puiName = m_surface.panel_name();
    if (!m_puiName.empty()) return m_puiName;
    pfc::string8 name;
    if (auto v2 = panels_ui_service_v2(); v2.is_valid() && v2->panel_name(m_surface.native(), name)) m_puiName = name.c_str();
    return m_puiName;
}

int Panel::dpi() { return scale_dpi() ? m_surface.dpi() : 96; }

bool Panel::dark_mode() {
    if (auto ui = ui_config_manager::tryGet(); ui.is_valid()) return ui->is_dark_mode();
    uint32_t bg = 0;
    if (!m_surface.ui_colour(UiColour::Background, bg)) return false;
    return (((bg >> 16) & 0xff) * 299 + ((bg >> 8) & 0xff) * 587 + (bg & 0xff) * 114) / 1000 < 128;
}

bool Panel::ui_colour(UiColour kind, uint32_t& argb) {
    const std::string name = panels_ui_panel_name();
    if (auto v2 = panels_ui_service_v2(); !name.empty() && v2.is_valid() && v2->get_colour(name.c_str(), (int)kind, argb)) return true;
    return m_surface.ui_colour(kind, argb);
}

bool Panel::ui_font(int kind, UiFont& font) {
    FontOverride own;
    if (kind != 5 && parse_font_override(panel_font(m_path), own)) {
        m_surface.ui_font(kind, font);
        font.face = own.face;
        if (own.px > 0) font.px = own.px;
        font.style = own.style;
        return true;
    }
    const bool host = m_surface.ui_font(kind, font);
    if (kind == 5) return host;
    const std::string name = panels_ui_panel_name();
    auto v2 = panels_ui_service_v2();
    pfc::string8 face;
    int px = 0, style = 0;
    const std::string chosen = default_font_face();
    if (!name.empty() && v2.is_valid() && v2->get_font(name.c_str(), kind, face, px, style)) {
        font.face = face.c_str();
        if (px > 0) font.px = (float)px;
        font.style = style;
    } else {
        if (!chosen.empty()) font.face = chosen;
        if (!host) font.px = ui::system_font_px();
        if (const int pt = default_font_size(); pt > 0) font.px = (float)std::lround(pt * 96.0 / 72.0);
    }
    if (font.face.empty()) font.face = chosen.empty() ? ui::system_font_face() : chosen;
    return true;
}

bool Panel::panels_ui_panel_rect(const std::string& name, pui::gfx::Rect& out) {
    auto v2 = panels_ui_service_v2();
    return v2.is_valid() && v2->get_panel_rect(name.c_str(), out.x, out.y, out.w, out.h);
}

bool Panel::panels_ui_transparent() {
    const std::string name = panels_ui_panel_name();
    auto v2 = panels_ui_service_v2();
    return !name.empty() && v2.is_valid() && v2->is_transparent(name.c_str());
}

bool Panel::paint_backdrop(pui::gfx::Canvas& canvas) {
    if (m_surface.has_backdrop()) return panels_ui_transparent();
    const std::string name = panels_ui_panel_name();
    auto v2 = panels_ui_service_v2();
    if (name.empty() || v2.is_empty() || !v2->is_transparent(name.c_str())) return false;
    const int w = canvas.width(), h = canvas.height();
    const double scale = canvas.device_scale() > 0 ? canvas.device_scale() : 1.0;
    pui::gfx::Pixels px;
    px.w = std::max(1, (int)std::lround(w * scale));
    px.h = std::max(1, (int)std::lround(h * scale));
    px.pargb.resize((size_t)px.w * px.h);
    if (!v2->get_backdrop(name.c_str(), px.pargb.data(), px.w, px.h)) return false;
    auto img = pui::gfx::image_from_pixels(px);
    if (!img) return false;
    canvas.draw_image(*img, pui::gfx::RectF{ 0, 0, (float)w, (float)h }, pui::gfx::RectF{ 0, 0, (float)img->width(), (float)img->height() });
    return true;
}

Tracks Panel::get_ui_selection() {
    metadb_handle_list list;
    ui_selection_manager::get()->get_selection(list);
    return wrap_all(list);
}

int Panel::recycler_count() {
    playlist_manager_v3::ptr pm;
    return playlist_manager_v3::tryGet(pm) ? (int)pm->recycler_get_count() : 0;
}

std::string Panel::recycler_name(int index) {
    playlist_manager_v3::ptr pm;
    if (!playlist_manager_v3::tryGet(pm) || index < 0 || (size_t)index >= pm->recycler_get_count()) return {};
    pfc::string8 name;
    pm->recycler_get_name((size_t)index, name);
    return name.c_str();
}

Tracks Panel::recycler_items(int index) {
    playlist_manager_v3::ptr pm;
    if (!playlist_manager_v3::tryGet(pm) || index < 0 || (size_t)index >= pm->recycler_get_count()) return {};
    metadb_handle_list list;
    pm->recycler_get_content((size_t)index, list);
    return wrap_all(list);
}

void Panel::recycler_purge(const std::vector<int>& indexes) {
    playlist_manager_v3::ptr pm;
    if (!playlist_manager_v3::tryGet(pm)) return;
    const size_t count = pm->recycler_get_count();
    bit_array_bittable mask(count);
    for (int i : indexes)
        if (i >= 0 && (size_t)i < count) mask.set((size_t)i, true);
    pm->recycler_purge(mask);
}

void Panel::recycler_restore(int index) {
    playlist_manager_v3::ptr pm;
    if (playlist_manager_v3::tryGet(pm) && index >= 0 && (size_t)index < pm->recycler_get_count()) pm->recycler_restore((size_t)index);
}

bool Panel::audio_chunk(double duration, double offset, AudioChunk& out) {
    if (m_vis.is_empty()) {
        visualisation_manager::ptr vm;
        if (!visualisation_manager::tryGet(vm)) return false;
        vm->create_stream(m_vis, visualisation_manager::KStreamFlagNewFFT);
        if (m_vis.is_empty()) return false;
    }
    double now = 0;
    audio_chunk_impl chunk;
    if (!m_vis->get_absolute_time(now) || !m_vis->get_chunk_absolute(chunk, now + offset, duration)) return false;
    out.channels = (int)chunk.get_channels();
    out.channelConfig = chunk.get_channel_config();
    out.sampleRate = (int)chunk.get_sample_rate();
    const audio_sample* d = chunk.get_data();
    out.data.assign(d, d + chunk.get_used_size());
    return true;
}

int Panel::message_box(const std::string& text, const std::string& caption, int type) { return m_surface.message_box(text, caption, type); }

void Panel::load_image_async(const std::string& path, ArtDone done) {
    auto abort = m_abort;
    std::thread([abort, path, done = std::move(done)]() mutable {
        auto img = pui::gfx::decode_image_file(path);
        if (abort->is_aborting()) return;
        fb2k::inMainThread([abort, img, path, done = std::move(done)]() {
            if (!abort->is_aborting()) done(img, path);
        });
    }).detach();
}

int Panel::playlist_count() { return (int)playlist_manager::get()->get_playlist_count(); }

int Panel::active_playlist() {
    const size_t p = playlist_manager::get()->get_active_playlist();
    return p == pfc_infinite ? -1 : (int)p;
}

void Panel::set_active_playlist(int p) {
    if (p >= 0 && p < playlist_count()) playlist_manager::get()->set_active_playlist((size_t)p);
}

int Panel::playing_playlist() {
    const size_t p = playlist_manager::get()->get_playing_playlist();
    return p == pfc_infinite ? -1 : (int)p;
}

std::string Panel::playlist_name(int p) {
    pfc::string8 n;
    if (p >= 0 && p < playlist_count()) playlist_manager::get()->playlist_get_name((size_t)p, n);
    return n.c_str();
}

std::string Panel::playlist_guid(int p) {
    playlist_manager_v5::ptr pm;
    if (p < 0 || p >= playlist_count() || !playlist_manager_v5::tryGet(pm)) return {};
    return pfc::print_guid(pm->playlist_get_guid((size_t)p)).c_str();
}

int Panel::find_playlist_by_guid(const std::string& guid) {
    playlist_manager_v5::ptr pm;
    const GUID g = pfc::GUID_from_text(guid.c_str());
    if (g == pfc::guid_null || !playlist_manager_v5::tryGet(pm)) return -1;
    const size_t p = pm->find_playlist_by_guid(g);
    return p == pfc_infinite ? -1 : (int)p;
}

int Panel::find_or_create_playlist(const std::string& name, bool unlocked) {
    auto pm = playlist_manager::get();
    const size_t p = unlocked ? pm->find_or_create_playlist_unlocked(name.c_str()) : pm->find_or_create_playlist(name.c_str());
    return p == pfc_infinite ? -1 : (int)p;
}

void Panel::clear_playlist(int p) {
    if (p >= 0 && p < playlist_count()) playlist_manager::get()->playlist_clear((size_t)p);
}

void Panel::insert_playlist_items(int p, int base, const Tracks& tracks, bool select) {
    if (p < 0 || p >= playlist_count()) return;
    const auto list = handles_of(tracks);
    auto pm = playlist_manager::get();
    const size_t at = std::min((size_t)std::max(0, base), pm->playlist_get_item_count((size_t)p));
    pm->playlist_insert_items((size_t)p, at, list, bit_array_val(select));
}

void Panel::execute_default_action(int p, int item) {
    if (p >= 0 && p < playlist_count() && item >= 0) playlist_manager::get()->playlist_execute_default_action((size_t)p, (size_t)item);
}

void Panel::library_event(JsEngine::LibraryChange kind, metadb_handle_list_cref items) {
    if (m_engine) m_engine->library_changed(kind, wrap_all(items));
}

void Panel::on_items_added(metadb_handle_list_cref items) { library_event(JsEngine::LibraryChange::Added, items); }
void Panel::on_items_removed(metadb_handle_list_cref items) { library_event(JsEngine::LibraryChange::Removed, items); }
void Panel::on_items_modified(metadb_handle_list_cref items) { library_event(JsEngine::LibraryChange::Changed, items); }

void Panel::on_playback_starting(play_control::t_track_command cmd, bool paused) {
    if (m_engine) m_engine->playback_starting((int)cmd, paused);
}

void Panel::on_playback_new_track(metadb_handle_ptr track) {
    if (m_engine) m_engine->playback_new_track(wrap(track));
}

void Panel::on_playback_stop(play_control::t_stop_reason reason) {
    if (m_engine) m_engine->playback_stop((int)reason);
}

void Panel::on_playback_pause(bool paused) {
    if (m_engine) m_engine->playback_pause(paused);
}

void Panel::on_playback_time(double t) {
    if (m_engine) m_engine->playback_time(t);
}

void Panel::on_playback_seek(double t) { invoke("on_playback_seek", { t }); }
void Panel::on_playback_edited(metadb_handle_ptr track) { invoke("on_playback_edited", { wrap(track) }); }
void Panel::on_playback_dynamic_info(const file_info&) { invoke("on_playback_dynamic_info"); }
void Panel::on_playback_dynamic_info_track(const file_info&) { invoke("on_playback_dynamic_info_track"); }
void Panel::on_volume_change(float db) { invoke("on_volume_change", { (double)db }); }

void Panel::invoke(const char* name, const std::vector<Arg>& args) {
    if (m_engine) m_engine->invoke(name, args);
}

void Panel::later(std::function<void()> fn) {
    auto abort = m_abort;
    fb2k::inMainThread([abort, fn = std::move(fn)]() {
        if (!abort->is_aborting()) fn();
    });
}

bool Panel::valid(int p) { return p >= 0 && p < playlist_count(); }

std::string Panel::load_properties() {
    std::error_code ec;
    for (const std::string& key : { stored_script_path(m_path), m_path }) {
        const std::string path = properties_file(key);
        if (std::filesystem::is_regular_file(fs_path(path), ec)) return read_file(path);
    }
    return {};
}

void Panel::save_properties(const std::string& json) {
    const std::string path = properties_file(stored_script_path(m_path));
    std::error_code ec;
    std::filesystem::create_directories(fs_path(path).parent_path(), ec);
    if (!write_file(path, json)) log::warn("js", "can't save the properties of " + label(m_path) + " to " + path);
}

void Panel::notify_others(const std::string& name, const std::string& json, const std::vector<NotifyItem>& items) {
    for (Panel* other : live()) {
        if (other == this) continue;
        other->later([other, name, json, items]() {
            if (other->m_engine) other->m_engine->notify_data(name, json, items);
        });
    }
}

void Panel::reload_script() {
    later([this]() { reload(); });
}

std::string Panel::profile_path() { return profile_dir(); }

std::string Panel::component_path() {
    const std::string p = core_api::get_my_full_path();
    return p.substr(0, p.find_last_of("/\\") + 1);
}

std::string Panel::foobar_path() { return ui::app_dir(); }

std::string Panel::version() { return core_version_info_v2::get()->get_version_as_text(); }

double Panel::volume() { return playback_control::get()->get_volume(); }
void Panel::set_volume(double db) { playback_control::get()->set_volume((float)db); }

bool Panel::flag(Flag f) {
    switch (f) {
    case Flag::StopAfterCurrent: return playback_control::get()->get_stop_after_current();
    case Flag::CursorFollowPlayback: return config_bool(standard_config_objects::bool_cursor_follows_playback);
    case Flag::PlaybackFollowCursor: return config_bool(standard_config_objects::bool_playback_follows_cursor);
    case Flag::AlwaysOnTop: {
        service_ptr_t<config_object> o;
        return config_object::g_find(o, standard_config_objects::bool_ui_always_on_top) ? o->get_data_bool_simple(false) : m_surface.always_on_top();
    }
    }
    return false;
}

void Panel::set_flag(Flag f, bool on) {
    switch (f) {
    case Flag::StopAfterCurrent: playback_control::get()->set_stop_after_current(on); break;
    case Flag::CursorFollowPlayback: set_config_bool(standard_config_objects::bool_cursor_follows_playback, on); break;
    case Flag::PlaybackFollowCursor: set_config_bool(standard_config_objects::bool_playback_follows_cursor, on); break;
    case Flag::AlwaysOnTop: {
        service_ptr_t<config_object> o;
        if (config_object::g_find(o, standard_config_objects::bool_ui_always_on_top)) o->set_data_bool(on);
        else if (on != m_surface.always_on_top()) {
            m_surface.set_always_on_top(on);
            broadcast("on_always_on_top_changed", { on });
        }
        break;
    }
    }
}

template <typename F> bool with_main_menu_command(const std::string& path, F&& f) {
    const bool nameOnly = path.find('/') == std::string::npos;
    for (auto cmds : mainmenu_commands::enumerate()) {
        const std::string prefix = nameOnly ? std::string() : main_menu_prefix(cmds->get_parent());
        for (t_uint32 i = 0; i < cmds->get_command_count(); ++i) {
            pfc::string8 name;
            cmds->get_name(i, name);
            if (!same_text(prefix + strip_accel(name.c_str()), path)) continue;
            f(cmds, i);
            return true;
        }
    }
    return false;
}

namespace {

mainmenu_node::ptr find_dynamic_node(const mainmenu_node::ptr& node, const std::string& prefix, const std::string& path) {
    if (node.is_empty()) return {};
    pfc::string8 text;
    t_uint32 flags = 0;
    node->get_display(text, flags);
    const std::string name = prefix + strip_accel(text.c_str());
    if (node->get_type() == mainmenu_node::type_command) return same_text(name, path) ? node : mainmenu_node::ptr();
    if (node->get_type() != mainmenu_node::type_group) return {};
    for (t_size i = 0; i < node->get_children_count(); ++i)
        if (auto hit = find_dynamic_node(node->get_child(i), name + "/", path); hit.is_valid()) return hit;
    return {};
}

bool run_dynamic_main_menu_command(const std::string& path) {
    for (auto cmds : mainmenu_commands::enumerate()) {
        mainmenu_commands_v2::ptr v2;
        if (!cmds->service_query_t(v2)) continue;
        const std::string prefix = main_menu_prefix(cmds->get_parent());
        for (t_uint32 i = 0; i < cmds->get_command_count(); ++i) {
            if (!v2->is_command_dynamic(i)) continue;
            if (auto node = find_dynamic_node(v2->dynamic_instantiate(i), prefix, path); node.is_valid()) {
                node->execute(nullptr);
                return true;
            }
        }
    }
    return false;
}

}

bool Panel::run_main_menu_command(const std::string& path) {
    if (with_main_menu_command(path, [](const mainmenu_commands::ptr& cmds, t_uint32 i) { cmds->execute(i, nullptr); })) return true;
    if (path.find('/') != std::string::npos && run_dynamic_main_menu_command(path)) return true;
    log::info("js", "[" + label(m_path) + "] no main menu command " + path);
    return false;
}

bool Panel::main_menu_command_checked(const std::string& path) {
    bool checked = false;
    with_main_menu_command(path, [&](const mainmenu_commands::ptr& cmds, t_uint32 i) {
        pfc::string8 text;
        t_uint32 flags = 0;
        if (cmds->get_display(i, text, flags))
            checked = (flags & (mainmenu_commands::flag_checked | mainmenu_commands::flag_radiochecked)) != 0;
    });
    return checked;
}

bool Panel::run_context_command(const std::string& path, const Tracks* tracks) {
    contextmenu_manager::ptr cm = contextmenu_manager::g_create();
    if (tracks) cm->init_context(handles_of(*tracks), 0);
    else cm->init_context_playlist(0);
    contextmenu_node* node = find_context_command(cm->get_root(), {}, path);
    if (!node) {
        log::info("js", "[" + label(m_path) + "] no context menu command " + path);
        return false;
    }
    node->execute();
    return true;
}

void Panel::popup_message(const std::string& text, const std::string& title) { popup_message::g_show(text.c_str(), title.c_str()); }

TrackPtr Panel::focus_item() {
    metadb_handle_ptr h;
    return playlist_manager::get()->activeplaylist_get_focus_item_handle(h) ? wrap(h) : nullptr;
}

Tracks Panel::query_items(const Tracks& tracks, const std::string& query, std::string& error) {
    try {
        search_filter::ptr filter = search_filter_manager::get()->create(query.c_str());
        const auto list = handles_of(tracks);
        auto hit = std::make_unique<bool[]>(list.get_count());
        filter->test_multi(list, hit.get());
        Tracks out;
        for (size_t i = 0; i < list.get_count(); ++i)
            if (hit[i]) out.push_back(wrap(list[i]));
        return out;
    } catch (const std::exception& e) {
        error = e.what();
    }
    return {};
}

bool Panel::library_enabled() { return library_manager::get()->is_library_enabled() || navidrome_in_library(); }

bool Panel::in_library(const TrackPtr& t) {
    auto h = handle_of(t);
    if (!h.is_valid()) return false;
    return library_manager::get()->is_item_in_library(h) || in_navidrome_library(h);
}

std::string Panel::library_relative_path(const TrackPtr& t) {
    auto h = handle_of(t);
    pfc::string8 out;
    if (!h.is_valid()) return {};
    if (library_manager::get()->get_relative_path(h, out)) return windows_separators(out.c_str());
    if (!in_navidrome_library(h)) return {};
    const titleformat_object::ptr obj = compiled(
        "$replace($if2(%album artist%,?),\\,-)\\$replace($if2(%album%,?),\\,-)\\$replace([$num(%tracknumber%,2) - ]%title%,\\,-)");
    if (obj.is_valid()) h->format_title(nullptr, out, obj, nullptr);
    return out.c_str();
}

std::string Panel::path_sort_key(const TrackPtr& t) {
    auto h = handle_of(t);
    if (!h.is_valid()) return {};
    if (!in_navidrome_library(h)) return h->get_path();
    return "navidrome://" + library_relative_path(t);
}

bool Panel::has_component(const std::string& name, bool dll) {
    for (auto c : componentversion::enumerate()) {
        pfc::string8 file, component;
        c->get_file_name(file);
        std::string stem = file.c_str();
        if (const auto dot = stem.find_last_of('.'); dot != std::string::npos) stem.erase(dot);
        if (same_text(stem, name) || same_text(file.c_str(), name)) return true;
        if (!dll) {
            c->get_component_name(component);
            if (same_text(component.c_str(), name)) return true;
        }
    }
    return false;
}

void Panel::exit_app() {
    later([]() { standard_commands::main_exit(); });
}

TrackInfo Panel::track_info(const TrackPtr& t) {
    TrackInfo out;
    auto h = handle_of(t);
    if (!h.is_valid()) return out;
    out.size = (long long)h->get_filesize();
    out.subsong = h->get_subsong_index();
    const t_filetimestamp ts = h->get_filetimestamp();
    if (ts != filetimestamp_invalid && ts > 116444736000000000ull) out.modified = (double)((ts - 116444736000000000ull) / 10000000ull);
    metadb_info_container::ptr info;
    if (!h->get_info_ref(info)) return out;
    const file_info& fi = info->info();
    out.length = fi.get_length();
    for (size_t i = 0; i < fi.meta_get_count(); ++i) {
        std::vector<std::string> values;
        for (size_t v = 0; v < fi.meta_enum_value_count(i); ++v) values.emplace_back(fi.meta_enum_value(i, v));
        out.meta.emplace_back(fi.meta_enum_name(i), std::move(values));
    }
    for (size_t i = 0; i < fi.info_get_count(); ++i) out.info.emplace_back(fi.info_enum_name(i), fi.info_enum_value(i));
    return out;
}

bool Panel::write_text_file(const std::string& path, const std::string& text) { return write_file(path, text); }

int Panel::playlist_item_count(int p) { return valid(p) ? (int)playlist_manager::get()->playlist_get_item_count((size_t)p) : 0; }

Tracks Panel::playlist_items(int p, bool selectedOnly) {
    if (!valid(p)) return {};
    metadb_handle_list list;
    if (selectedOnly) playlist_manager::get()->playlist_get_selected_items((size_t)p, list);
    else playlist_manager::get()->playlist_get_all_items((size_t)p, list);
    return wrap_all(list);
}

std::vector<bool> Panel::playlist_selection(int p) {
    if (!valid(p)) return {};
    auto pm = playlist_manager::get();
    const size_t n = pm->playlist_get_item_count((size_t)p);
    pfc::bit_array_bittable mask(n);
    pm->playlist_get_selection_mask((size_t)p, mask);
    std::vector<bool> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = mask.get(i);
    return out;
}

void Panel::set_playlist_selection(int p, const std::vector<int>& items, bool state) {
    if (!valid(p)) return;
    auto pm = playlist_manager::get();
    const size_t n = pm->playlist_get_item_count((size_t)p);
    pfc::bit_array_bittable affected(n);
    for (int i : items)
        if (i >= 0 && (size_t)i < n) affected.set((size_t)i, true);
    pm->playlist_set_selection((size_t)p, affected, pfc::bit_array_val(state));
}

void Panel::clear_playlist_selection(int p) {
    if (valid(p)) playlist_manager::get()->playlist_clear_selection((size_t)p);
}

void Panel::remove_playlist_selection(int p, bool crop) {
    if (valid(p)) playlist_manager::get()->playlist_remove_selection((size_t)p, crop);
}

void Panel::move_playlist_selection(int p, int delta) {
    if (valid(p)) playlist_manager::get()->playlist_move_selection((size_t)p, delta);
}

int Panel::playlist_focus(int p) { return valid(p) ? index_or_none(playlist_manager::get()->playlist_get_focus_item((size_t)p)) : -1; }

void Panel::set_playlist_focus(int p, int item) {
    if (valid(p) && item >= 0 && item < playlist_item_count(p)) playlist_manager::get()->playlist_set_focus_item((size_t)p, (size_t)item);
}

void Panel::ensure_visible(int p, int item) {
    if (valid(p) && item >= 0 && item < playlist_item_count(p)) playlist_manager::get()->playlist_ensure_visible((size_t)p, (size_t)item);
}

int Panel::create_playlist(int p, const std::string& name) {
    auto pm = playlist_manager::get();
    const size_t at = p < 0 || p > playlist_count() ? pfc_infinite : (size_t)p;
    return index_or_none(name.empty() ? pm->create_playlist_autoname(at) : pm->create_playlist(name.c_str(), name.size(), at));
}

int Panel::duplicate_playlist(int p, const std::string& name) {
    if (!valid(p)) return -1;
    auto pm = playlist_manager::get();
    metadb_handle_list items;
    pm->playlist_get_all_items((size_t)p, items);
    const int at = create_playlist(p + 1, name.empty() ? playlist_name(p) : name);
    if (at >= 0) pm->playlist_insert_items((size_t)at, 0, items, pfc::bit_array_false());
    return at;
}

bool Panel::remove_playlist(int p, bool switchActive) {
    if (!valid(p)) return false;
    auto pm = playlist_manager::get();
    return switchActive ? pm->remove_playlist_switch((size_t)p) : pm->remove_playlist((size_t)p);
}

bool Panel::rename_playlist(int p, const std::string& name) {
    return valid(p) && playlist_manager::get()->playlist_rename((size_t)p, name.c_str(), name.size());
}

bool Panel::move_playlist(int from, int to) {
    const int n = playlist_count();
    if (!valid(from) || to < 0 || to >= n) return false;
    std::vector<size_t> order;
    for (int i = 0; i < n; ++i)
        if (i != from) order.push_back((size_t)i);
    order.insert(order.begin() + to, (size_t)from);
    return playlist_manager::get()->reorder(order.data(), order.size());
}

bool Panel::playlist_is_auto(int p) { return valid(p) && autoplaylist_manager::get()->is_client_present((size_t)p); }
bool Panel::playlist_is_locked(int p) { return valid(p) && playlist_manager::get()->playlist_lock_is_present((size_t)p); }

int Panel::create_autoplaylist(int p, const std::string& name, const std::string& query, const std::string& sort, int flags) {
    const int at = create_playlist(p, name);
    if (at < 0) return -1;
    try {
        autoplaylist_manager::get()->add_client_simple(query.c_str(), sort.c_str(), (size_t)at, (t_uint32)flags);
    } catch (const std::exception& e) {
        console("error: CreateAutoPlaylist: " + std::string(e.what()));
        playlist_manager::get()->remove_playlist((size_t)at);
        return -1;
    }
    return at;
}

void Panel::show_autoplaylist_ui(int p) {
    if (!playlist_is_auto(p)) return;
    try {
        autoplaylist_manager::get()->query_client((size_t)p)->show_ui((size_t)p);
    } catch (const std::exception& e) {
        log::warn("js", "autoplaylist UI: " + std::string(e.what()));
    }
}

int Panel::playback_order() { return (int)playlist_manager::get()->playback_order_get_active(); }

void Panel::set_playback_order(int order) {
    auto pm = playlist_manager::get();
    if (order >= 0 && (size_t)order < pm->playback_order_get_count()) pm->playback_order_set_active((size_t)order);
}

ItemLocation Panel::playing_location() {
    size_t pl = 0, item = 0;
    if (!playlist_manager::get()->get_playing_item_location(&pl, &item)) return {};
    return { (int)pl, (int)item };
}

bool Panel::sort_playlist(int p, const std::string& pattern, bool selOnly) {
    return valid(p) && playlist_manager::get()->playlist_sort_by_format((size_t)p, pattern.empty() ? nullptr : pattern.c_str(), selOnly);
}

bool Panel::reorder_playlist(int p, const std::vector<int>& order) {
    if (!valid(p) || (int)order.size() != playlist_item_count(p)) return false;
    std::vector<size_t> o(order.begin(), order.end());
    return playlist_manager::get()->playlist_reorder_items((size_t)p, o.data(), o.size());
}

void Panel::undo_backup(int p) {
    if (valid(p)) playlist_manager::get()->playlist_undo_backup((size_t)p);
}

void Panel::queue_add(const TrackPtr& t) {
    if (auto h = handle_of(t); h.is_valid()) playlist_manager::get()->queue_add_item(h);
}

void Panel::queue_add_playlist_item(int p, int item) {
    if (valid(p) && item >= 0 && item < playlist_item_count(p)) playlist_manager::get()->queue_add_item_playlist((size_t)p, (size_t)item);
}

void Panel::queue_flush() { playlist_manager::get()->queue_flush(); }

void Panel::queue_remove(const std::vector<int>& indices) {
    auto pm = playlist_manager::get();
    const size_t n = pm->queue_get_count();
    pfc::bit_array_bittable mask(n);
    bool any = false;
    for (int i : indices)
        if (i >= 0 && (size_t)i < n) mask.set((size_t)i, any = true);
    if (any) pm->queue_remove_mask(mask);
}

int Panel::popup_menu(int x, int y, const Menu& menu) { return m_surface.popup_menu(x, y, menu); }

MenuSourcePtr Panel::context_menu(ContextKind kind, const Tracks& tracks) {
    contextmenu_manager::ptr cm = contextmenu_manager::g_create();
    switch (kind) {
    case ContextKind::Tracks: cm->init_context(handles_of(tracks), contextmenu_manager::flag_show_shortcuts); break;
    case ContextKind::Playlist: cm->init_context_playlist(contextmenu_manager::flag_show_shortcuts); break;
    case ContextKind::NowPlaying: {
        metadb_handle_ptr h;
        if (playback_control::get()->get_now_playing(h)) cm->init_context(pfc::list_single_ref_t<metadb_handle_ptr>(h), contextmenu_manager::flag_show_shortcuts);
        else cm->init_context(metadb_handle_list(), contextmenu_manager::flag_show_shortcuts);
        break;
    }
    }
    return std::make_shared<SdkContextMenu>(cm);
}

MenuSourcePtr Panel::main_menu(const std::string& root) {
    const GUID* guid = main_menu_root(root);
    if (!guid) return nullptr;
    auto mm = standard_api_create_t<mainmenu_manager>();
    mainmenu_manager_v2::ptr v2;
    if (!mm->service_query_t(v2)) return nullptr;
    v2->instantiate(*guid);
    return std::make_shared<SdkMainMenu>(v2->generate_menu(mainmenu_manager::flag_show_shortcuts));
}

void Panel::set_cursor(int idc) { m_surface.set_cursor(idc); }

bool Panel::input_box(const std::string& prompt, const std::string& caption, std::string& value) {
    return m_surface.input_box(prompt, caption, value);
}

std::vector<QueueItem> Panel::queue_items() {
    pfc::list_t<t_playback_queue_item> items;
    playlist_manager::get()->queue_get_contents(items);
    std::vector<QueueItem> out;
    for (size_t i = 0; i < items.get_count(); ++i) {
        const auto& q = items[i];
        const bool in_playlist = q.m_playlist != SIZE_MAX && q.m_item != SIZE_MAX;
        out.push_back({ wrap(q.m_handle), in_playlist ? (int)q.m_playlist : -1, in_playlist ? (int)q.m_item : -1 });
    }
    return out;
}

int Panel::replaygain_mode() { return (int)replaygain_manager::get()->get_core_settings().m_source_mode; }

void Panel::set_replaygain_mode(int mode) {
    auto rg = replaygain_manager::get();
    t_replaygain_config cfg = rg->get_core_settings();
    cfg.m_source_mode = (t_uint32)mode;
    rg->set_core_settings(cfg);
}

std::vector<OutputDevice> Panel::output_devices() {
    std::vector<OutputDevice> out;
    auto api = output_manager_v2::tryGet();
    if (!api.is_valid()) return out;
    const outputCoreConfig_t cur = api->getCoreConfig();
    api->listDevices([&](const char* name, const GUID& output, const GUID& device) {
        out.push_back({ name, text_of(output), text_of(device), output == cur.m_output && device == cur.m_device });
    });
    return out;
}

bool Panel::set_output_device(const std::string& output, const std::string& device) {
    auto api = output_manager_v2::tryGet();
    if (!api.is_valid()) return false;
    api->setCoreConfigDevice(guid_of(output), guid_of(device));
    return true;
}

std::vector<std::string> Panel::dsp_presets(int& selected) {
    std::vector<std::string> out;
    selected = -1;
    auto api = dsp_config_manager_v2::tryGet();
    if (!api.is_valid()) return out;
    for (size_t i = 0, n = api->get_preset_count(); i < n; ++i) {
        pfc::string8 name;
        api->get_preset_name(i, name);
        out.push_back(name.c_str());
    }
    selected = index_or_none(api->get_selected_preset());
    return out;
}

bool Panel::set_dsp_preset(int index) {
    auto api = dsp_config_manager_v2::tryGet();
    if (!api.is_valid() || index < 0 || (size_t)index >= api->get_preset_count()) return false;
    api->select_preset((size_t)index);
    return true;
}

bool Panel::library_search(const std::string& query) {
    auto api = library_search_ui::tryGet();
    if (!api.is_valid()) return false;
    api->show(query.c_str());
    return true;
}

unsigned Panel::playlist_lock_mask(int p) { return valid(p) ? playlist_manager::get()->playlist_lock_get_filter_mask((size_t)p) : 0; }

std::string Panel::playlist_lock_name(int p) {
    pfc::string8 name;
    if (!valid(p) || !playlist_manager::get()->playlist_lock_query_name((size_t)p, name)) return {};
    return name.c_str();
}

bool Panel::set_playlist_lock(int p, unsigned mask) {
    if (!valid(p)) return false;
    auto pm = playlist_manager::get();
    auto& locks = js_locks();
    auto it = std::find_if(locks.begin(), locks.end(), [p](const service_ptr_t<JsLock>& l) { return l->index == (size_t)p; });
    if (it == locks.end() && pm->playlist_lock_is_present((size_t)p)) return false;
    if (it != locks.end()) {
        service_ptr_t<JsLock> old = *it;
        locks.erase(it);
        pm->playlist_lock_uninstall((size_t)p, old);
    }
    if (!mask) return true;
    auto lock = fb2k::service_new<JsLock>((t_uint32)mask);
    lock->index = (size_t)p;
    if (!pm->playlist_lock_install((size_t)p, lock)) return false;
    locks.push_back(lock);
    return true;
}

void Panel::drag(Drag kind, int x, int y, unsigned mask, DropAction& action) {
    if (m_engine) m_engine->drag(kind, x, y, mask, action);
    else action.effect = 0;
}

process_locations_notify::ptr Panel::drop_notify(const DropAction& action) {
    auto abort = m_abort;
    return process_locations_notify::create([this, abort, action](metadb_handle_list_cref items) {
        if (abort->is_aborting() || !items.get_count() || !valid(action.playlist)) return;
        auto pm = playlist_manager::get();
        const auto p = (size_t)action.playlist;
        const size_t at = std::min((size_t)std::max(0, action.base), pm->playlist_get_item_count(p));
        if (action.toSelect) pm->playlist_clear_selection(p);
        pm->playlist_insert_items(p, at, items, bit_array_val(action.toSelect));
        if (!action.toSelect) return;
        pm->set_active_playlist(p);
        pm->playlist_set_focus_item(p, at);
    });
}

void Panel::drop_locations(const std::vector<std::string>& paths, const DropAction& action) {
    if (paths.empty()) return;
    pfc::list_t<const char*> urls;
    for (const auto& p : paths) urls.add_item(p.c_str());
    playlist_incoming_item_filter_v2::get()->process_locations_async(urls, playlist_incoming_item_filter_v2::op_flag_delay_ui, nullptr,
                                                                     nullptr, nullptr, drop_notify(action));
}

void Panel::add_locations(int p, const std::vector<std::string>& paths, bool select) {
    if (!valid(p)) return;
    DropAction action;
    action.playlist = p;
    action.base = playlist_item_count(p);
    action.toSelect = select;
    drop_locations(paths, action);
}

int Panel::drag_tracks(const Tracks& tracks, int effects) {
    auto handles = handles_of(tracks);
    return handles.get_count() ? m_surface.drag_tracks(handles, effects) : 0;
}

bool Panel::copy_tracks(const Tracks& tracks) {
    auto handles = handles_of(tracks);
    return handles.get_count() && ui::copy_tracks(handles);
}

bool Panel::clipboard_has_tracks() { return ui::clipboard_has_tracks(); }

Tracks Panel::clipboard_tracks() {
    metadb_handle_list out;
    return ui::clipboard_tracks(out) ? wrap_all(out) : Tracks();
}

}
