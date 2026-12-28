#include "core/fs_util.h"
#include "core/js_api_util.h"
#include "core/js_engine.h"
#include "platform/mac/mac_canvas.h"
#import <Foundation/Foundation.h>
#import <CoreText/CoreText.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct StillTrack : jsp::Track {
    std::string path;
    std::map<std::string, std::string> fields;
};

struct StillHost : jsp::JsHost {
    std::map<std::string, std::string> fields;
    bool playing = false, paused = false, reloadAsked = false;
    double time = 0, length = 0;
    pui::gfx::ImagePtr art;
    std::string artPath;
    jsp::TrackPtr playingTrack = std::make_shared<StillTrack>();
    jsp::Tracks library;
    std::vector<jsp::LibraryAlbum> albums;
    std::map<int, int> timers;
    std::string profile, properties, component;
    std::string profile_path() override { return profile; }
    std::string component_path() override { return component; }
    std::string bundled_import(const std::string& name) override {
        std::string text;
        const std::string path = name == "lodash" ? std::string(JSP_THIRD_PARTY "lodash/lodash.js")
            : name.rfind("docs/", 0) == 0 && name.find("..") == std::string::npos ? std::string(JSP_THIRD_PARTY "smp_docs/") + name.substr(5) : std::string();
        return !path.empty() && read_text_file(path, text) ? text : std::string();
    }
    std::string jsp3_path() override { return profile.empty() ? std::string() : profile + "foo_js_panel/jsp3/"; }
    std::string load_properties() override { return properties; }
    std::vector<std::string> playlists = { "Default" };
    std::vector<std::string> guids = { guid_text(0) };
    int guidSerial = 0;
    static std::string guid_text(int n) {
        char out[40];
        snprintf(out, sizeof out, "%08X-0000-0000-0000-000000000000", n);
        return out;
    }
    std::map<int, jsp::Tracks> items;
    int active = 0;
    int playlist_count() override { return (int)playlists.size(); }
    int active_playlist() override { return active; }
    void set_active_playlist(int p) override {
        if (p >= 0 && p < (int)playlists.size()) active = p;
    }
    std::string playlist_name(int p) override { return p >= 0 && p < (int)playlists.size() ? playlists[(size_t)p] : std::string(); }
    std::string playlist_guid(int p) override { return p >= 0 && p < (int)guids.size() ? guids[(size_t)p] : std::string(); }
    int find_playlist_by_guid(const std::string& guid) override {
        for (size_t i = 0; i < guids.size(); ++i)
            if (guids[i] == guid) return (int)i;
        return -1;
    }
    int create_playlist(int p, const std::string& name) override {
        const int at = p < 0 || p > (int)playlists.size() ? (int)playlists.size() : p;
        playlists.insert(playlists.begin() + at, name.empty() ? "New Playlist" : name);
        guids.insert(guids.begin() + at, guid_text(++guidSerial));
        return at;
    }
    int find_or_create_playlist(const std::string& name, bool) override {
        for (size_t i = 0; i < playlists.size(); ++i)
            if (playlists[i] == name) return (int)i;
        return create_playlist(-1, name);
    }
    bool rename_playlist(int p, const std::string& name) override {
        if (p < 0 || p >= (int)playlists.size()) return false;
        playlists[(size_t)p] = name;
        return true;
    }
    bool remove_playlist(int p, bool) override {
        if (p < 0 || p >= (int)playlists.size()) return false;
        playlists.erase(playlists.begin() + p);
        guids.erase(guids.begin() + p);
        return true;
    }
    int playlist_item_count(int p) override { return (int)items[p].size(); }
    jsp::Tracks playlist_items(int p, bool) override { return items[p]; }
    std::string sandbox;
    bool may_write(const std::string& path) override {
        if (sandbox.empty()) return true;
        std::error_code ec;
        const auto root = std::filesystem::weakly_canonical(jsp::fs_path(sandbox), ec);
        const auto target = std::filesystem::weakly_canonical(jsp::fs_path(path), ec);
        const auto rel = target.lexically_relative(root);
        return !ec && !rel.empty() && *rel.begin() != "..";
    }
    bool write_text_file(const std::string& path, const std::string& text) override { return may_write(path) && jsp::write_file(path, text); }
    bool save_png(const pui::gfx::Image& img, const std::string& path) override {
        return may_write(path) && pui::gfx::encode_png_file(img, path, std::max(1, img.width()));
    }
    bool repainted = false;
    void repaint() override { repainted = true; }
    void repaint_rect(const pui::gfx::Rect&) override {}
    void set_timer(int id, int ms) override { timers[id] = ms; }
    void kill_timer(int id) override { timers.erase(id); }
    jsp::TrackPtr now_playing() override { return playing ? playingTrack : nullptr; }
    jsp::Tracks library_items() override { return library; }
    std::string track_path(const jsp::TrackPtr& t) override {
        auto* s = dynamic_cast<StillTrack*>(t.get());
        return s ? s->path : std::string();
    }
    std::vector<std::string> format_tracks(const std::string& expr, const jsp::Tracks& tracks) override {
        std::vector<std::string> out;
        for (const auto& t : tracks) {
            auto* s = dynamic_cast<StillTrack*>(t.get());
            auto it = s ? s->fields.find(expr) : decltype(s->fields.end()){};
            out.push_back(s && it != s->fields.end() ? it->second : std::string());
        }
        return out;
    }
    void album_art(const jsp::TrackPtr&, int, jsp::ArtDone done) override { done(art, art ? artPath : std::string()); }
    pui::gfx::ImagePtr load_image(const std::string& path) override { return pui::gfx::decode_image_file(path); }
    bool image_pixels(const pui::gfx::Image& img, pui::gfx::Pixels& out) override { return pui::gfx::image_pixels(img, out); }
    pui::gfx::ImagePtr image_from_pixels(const pui::gfx::Pixels& px) override { return pui::gfx::image_from_pixels(px); }
    std::unique_ptr<pui::gfx::Canvas> pixels_canvas(pui::gfx::Pixels& px, double scale) override { return pui::gfx::pixels_canvas(px, scale); }
    pui::gfx::ImagePtr album_art_sync(const jsp::TrackPtr&, int, std::string& path) override {
        path = art ? artPath : std::string();
        return art;
    }
    jsp::LibraryState navidrome_state() override { return albums.empty() ? jsp::LibraryState::Missing : jsp::LibraryState::Ready; }
    void navidrome_albums(jsp::AlbumsDone done) override { done(albums, std::string()); }
    std::string titleformat(const std::string& expr) override {
        auto it = fields.find(expr);
        return it == fields.end() ? std::string() : it->second;
    }
    bool is_playing() override { return playing; }
    bool is_paused() override { return paused; }
    double playback_time() override { return time; }
    double playback_length() override { return length; }
    void playback(jsp::Playback) override {}
    void console(const std::string& text) override { std::fprintf(stderr, "%s\n", text.c_str()); }
    void reload_script() override { reloadAsked = true; }
    void missing_api(const std::string& name) override { std::fprintf(stderr, "not implemented: %s\n", name.c_str()); }
    bool register_font(const std::string& path) override {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        CFErrorRef error = nullptr;
        bool ok = url && CTFontManagerRegisterFontsForURL((__bridge CFURLRef)url, kCTFontManagerScopeProcess, &error);
        if (!ok) ok = error && CFErrorGetCode(error) == kCTFontManagerErrorAlreadyRegistered;
        if (error) CFRelease(error);
        if (ok) {
            for (const auto& [family, postscript] : jsp::font_aliases(jsp::read_file(path))) pui::gfx::register_font_alias(family, postscript);
            pui::gfx::fonts_changed();
        }
        return ok;
    }
    bool read_text_file(const std::string& path, std::string& out) override {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(jsp::fs_path(path), ec)) return false;
        out = jsp::decode_text(jsp::read_file(path));
        return true;
    }
};

int usage() {
    std::fprintf(stderr,
                 "usage: render_script --typings OUT.d.ts\n"
                 "       render_script SCRIPT.js OUT.png [--size WxH] [--scale S] [--playing] [--paused]\n"
                 "                     [--time SECONDS] [--length SECONDS] [--field 'EXPR=VALUE']... [--art IMAGE]\n"
                 "                     [--library FILE.tsv] [--navidrome FILE.tsv] [--click X,Y]...\n"
                 "                     [--profile DIR] [--component DIR] [--properties FILE.json] [--sandbox DIR] [--new-track] [--rounds N]\n"
                 "Runs SCRIPT.js in the JS Panel engine (resize, N rounds of pending timers (3), clicks, then\n"
                 "on_paint) on a CoreGraphics canvas and writes the frame as a PNG. --field answers\n"
                 "fb.TitleFormat(EXPR).Eval();\n"
                 "--art is every album art request's image; --library is the Media Library, a TSV whose first\n"
                 "line holds titleformat expressions and each further line one track's values; --navidrome is\n"
                 "the server's albums, TSV lines id, name, artist, artist id, year, song count. --profile is\n"
                 "fb.ProfilePath, --component fb.ComponentPath (default PROFILE/user-components/foo_js_panel/), --properties the panel's window.GetProperty values (JSON). --sandbox refuses\n"
                 "every file write, move or delete outside DIR (shell commands, the network and the clipboard\n"
                 "are never reached from this tool). --new-track sends on_playback_new_track after loading.\n");
    return 2;
}

}

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    if (std::string(argv[1]) == "--typings") {
        const std::string text = jsp::api_typings();
        FILE* f = std::fopen(argv[2], "wb");
        if (!f || text.empty()) return 1;
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
        return 0;
    }
    const std::string script = argv[1], out = argv[2];
    int w = 600, h = 56;
    double scale = 1;
    int rounds = 3;
    StillHost host;
    std::vector<std::pair<int, int>> clicks;
    bool newTrack = false;
    auto read_tsv = [](const char* path) {
        std::vector<std::vector<std::string>> rows;
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
            std::vector<std::string> cells;
            std::stringstream ss(line);
            std::string cell;
            while (std::getline(ss, cell, '\t')) cells.push_back(cell);
            if (!cells.empty()) rows.push_back(cells);
        }
        return rows;
    };
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "--size") {
            const char* v = next();
            if (!v || std::sscanf(v, "%dx%d", &w, &h) != 2) return usage();
        } else if (a == "--scale") {
            const char* v = next();
            if (!v) return usage();
            scale = std::atof(v);
        } else if (a == "--rounds") {
            const char* v = next();
            if (!v) return usage();
            rounds = std::max(0, std::atoi(v));
        } else if (a == "--playing") host.playing = true;
        else if (a == "--paused") host.paused = true;
        else if (a == "--time") {
            const char* v = next();
            if (!v) return usage();
            host.time = std::atof(v);
        } else if (a == "--length") {
            const char* v = next();
            if (!v) return usage();
            host.length = std::atof(v);
        } else if (a == "--art") {
            const char* v = next();
            if (!v || !(host.art = pui::gfx::decode_image_file(v))) return usage();
            host.artPath = v;
        } else if (a == "--library") {
            const char* v = next();
            if (!v) return usage();
            const auto rows = read_tsv(v);
            for (size_t r = 1; r < rows.size(); ++r) {
                auto t = std::make_shared<StillTrack>();
                t->path = "track" + std::to_string(r);
                for (size_t c = 0; c < rows[0].size() && c < rows[r].size(); ++c) t->fields[rows[0][c]] = rows[r][c];
                host.library.push_back(t);
            }
        } else if (a == "--navidrome") {
            const char* v = next();
            if (!v) return usage();
            for (const auto& r : read_tsv(v))
                if (r.size() >= 6) host.albums.push_back({ r[0], r[1], r[2], r[3], "", "", std::atoi(r[4].c_str()), std::atoi(r[5].c_str()) });
        } else if (a == "--click") {
            const char* v = next();
            int x = 0, y = 0;
            if (!v || std::sscanf(v, "%d,%d", &x, &y) != 2) return usage();
            clicks.emplace_back(x, y);
        } else if (a == "--profile") {
            const char* v = next();
            if (!v) return usage();
            host.profile = v;
            if (!host.profile.empty() && host.profile.back() != '/') host.profile += '/';
        } else if (a == "--component") {
            const char* v = next();
            if (!v) return usage();
            host.component = v;
            if (!host.component.empty() && host.component.back() != '/') host.component += '/';
        } else if (a == "--new-track") {
            newTrack = true;
        } else if (a == "--sandbox") {
            const char* v = next();
            if (!v) return usage();
            host.sandbox = v;
        } else if (a == "--properties") {
            const char* v = next();
            if (!v || !host.read_text_file(v, host.properties)) return usage();
        } else if (a == "--field") {
            const char* v = next();
            const char* eq = v ? std::strchr(v, '=') : nullptr;
            if (!eq) return usage();
            host.fields[std::string(v, eq)] = eq + 1;
        } else return usage();
    }
    std::string source;
    if (!host.read_text_file(script, source)) {
        std::fprintf(stderr, "can't read %s\n", script.c_str());
        return 1;
    }
    if (auto* t = dynamic_cast<StillTrack*>(host.playingTrack.get())) {
        t->fields = host.fields;
        if (t->path.empty()) t->path = "now-playing";
    }
    if (host.component.empty() && !host.profile.empty()) host.component = host.profile + "user-components/foo_js_panel/";
    if (!host.profile.empty()) {
        NSString* dir = [NSString stringWithUTF8String:(host.profile + "foo_js_panel/fonts").c_str()];
        for (NSString* f in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:dir error:nil]) {
            NSURL* url = [NSURL fileURLWithPath:[dir stringByAppendingPathComponent:f]];
            if (host.register_font(url.path.UTF8String)) std::fprintf(stderr, "font loaded: %s\n", f.UTF8String);
        }
    }
    std::unique_ptr<jsp::JsEngine> owner;
    for (int load = 0; load < 4 && (load == 0 || host.reloadAsked); ++load) {
        if (load > 0) std::fprintf(stderr, "window.Reload: loading the script again\n");
        host.reloadAsked = false;
        host.timers.clear();
        owner.reset();
        owner = std::make_unique<jsp::JsEngine>(host);
        owner->load(source, script);
        owner->resize(w, h);
        if (newTrack) owner->playback_new_track(host.playingTrack);
        for (int round = 0; round < rounds && !host.timers.empty() && !host.reloadAsked; ++round) {
            const auto pending = host.timers;
            for (const auto& [id, ms] : pending) owner->timer(id);
        }
    }
    jsp::JsEngine& engine = *owner;
    for (const auto& [x, y] : clicks) {
        engine.mouse(jsp::Mouse::LeftDown, x, y, 1);
        engine.mouse(jsp::Mouse::LeftUp, x, y, 0);
    }
    host.repainted = false;
    auto canvas = std::make_unique<pui::gfx::CGCanvas>(w, h, scale);
    engine.paint(*canvas);
    if (host.repainted && !engine.failed()) {
        canvas = std::make_unique<pui::gfx::CGCanvas>(w, h, scale);
        engine.paint(*canvas);
    }
    if (engine.failed()) {
        std::fprintf(stderr, "script error: %s\n", engine.error().c_str());
        return 1;
    }
    CGImageRef img = canvas->copy_image();
    pui::gfx::ImagePtr image = pui::gfx::image_from_cgimage(img, scale);
    if (!image || !pui::gfx::encode_png_file(*image, out, (int)(w * scale))) {
        std::fprintf(stderr, "can't write %s\n", out.c_str());
        return 1;
    }
    std::printf("%s\n", out.c_str());
    return 0;
}
