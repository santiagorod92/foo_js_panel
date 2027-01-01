#include "script_catalog.h"
#include "fs_util.h"
#include "packages.h"
#include <algorithm>
#include <cctype>
#include <filesystem>

namespace jsp {

namespace {

using Kind = CatalogEntry::Kind;
using Target = CatalogEntry::Target;

bool is_font(const std::string& name) {
    std::string ext = name.size() > 4 ? name.substr(name.size() - 4) : "";
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return ext == ".ttf" || ext == ".otf" || ext == ".ttc";
}

std::string join(const std::string& dir, const std::string& rel) {
    std::string out = dir;
    if (!out.empty() && out.back() != '/' && out.back() != '\\') out += kPathSep;
    for (char c : rel) out += c == '/' ? kPathSep : c;
    return out;
}

}

const std::vector<CatalogEntry>& script_catalog() {
    static const std::vector<CatalogEntry> list = {
        { "library-tree", "Library Tree", "regorxxx", "regorxxx/Library-Tree-SMP", "bdbdb84a05758de7ea8a00d7576165627e2877e2",
          Kind::Script, Target::Scripts, "library_tree.js", "", "Your library as a tree, with album art and filters." },
        { "playlist-manager", "Playlist Manager", "regorxxx", "regorxxx/Playlist-Manager-SMP", "6cafe39bbdb1666b7a8675c2b5c869a02414482c",
          Kind::Script, Target::Scripts, "playlist_manager.js", "", "Playlist files and folders, kept in sync with foobar2000." },
        { "world-map", "World Map", "regorxxx", "regorxxx/World-Map-SMP", "026d7eb59aaaf40bc6ba98bd1f647702d9020e54",
          Kind::Script, Target::Scripts, "world_map.js", "", "The artists you play, on a map of their countries." },
        { "find-and-play", "Find & Play", "Wil-B", "Wil-B/Find-and-Play", "9c8bbca894fec40a9bf3730ef65e0092534686f1",
          Kind::Package, Target::Scripts, "main.js", "", "Search the web for a track or artist and play it." },
        { "georgia-reborn", "Georgia-ReBORN", "TT", "TT-ReBORN/Georgia-ReBORN", "1b785b0a8285984554f91cf9d9388eb899f454a7",
          Kind::Script, Target::Profile, "georgia-reborn/scripts/Base/gr-async-loader.js", "georgia-reborn/fonts/{os}",
          "A whole player in one panel: give the panel the whole window." },
    };
    return list;
}

std::string catalog_url(const CatalogEntry& e) { return "https://codeload.github.com/" + e.repo + "/zip/" + e.commit; }

std::string catalog_fonts_dir(const CatalogEntry& e, bool windows) {
    std::string dir = e.fonts;
    const size_t at = dir.find("{os}");
    if (at != std::string::npos) dir.replace(at, 4, windows ? "Windows" : "Linux");
    return dir;
}

CatalogFiles unpack_catalog_zip(const CatalogEntry& e, const std::string& zip, bool windows) {
    CatalogFiles out;
    if (e.kind == Kind::Package) {
        PackageZip pkg = read_package_zip(zip);
        out.error = pkg.error;
        out.package = pkg.id;
        out.files = std::move(pkg.files);
        return out;
    }
    ZipFolder folder = read_zip_folder(zip, e.entry);
    out.error = folder.error;
    out.files = std::move(folder.files);
    const std::string fonts = catalog_fonts_dir(e, windows);
    if (!fonts.empty())
        for (const auto& [rel, data] : out.files)
            if (rel.size() > fonts.size() + 1 && rel.compare(0, fonts.size() + 1, fonts + "/") == 0 && is_font(rel) &&
                rel.find('/', fonts.size() + 1) == std::string::npos)
                out.fonts.emplace_back(rel.substr(fonts.size() + 1), data);
    return out;
}

CatalogInstall install_catalog(const CatalogEntry& e, const CatalogFiles& files, const std::string& profileDir) {
    namespace fs = std::filesystem;
    CatalogInstall out;
    if (!files.error.empty() || files.files.empty()) {
        out.error = files.error.empty() ? "the download has no files" : files.error;
        return out;
    }
    const std::string base = join(profileDir, "foo_js_panel");
    std::error_code ec;
    if (e.kind == Kind::Package) {
        PackageZip pkg{ files.package, e.name, {}, files.files };
        if (!install_package(pkg, join(base, "packages"), out.error)) return out;
        out.script = join(join(join(base, "packages"), files.package), e.entry);
    } else if (e.target == Target::Scripts) {
        if (!install_folder(files.files, join(base, "scripts"), e.id, out.error)) return out;
        out.script = join(join(join(base, "scripts"), e.id), e.entry);
    } else {
        for (const auto& [rel, data] : files.files) {
            const std::string path = join(profileDir, rel);
            fs::create_directories(fs_path(path).parent_path(), ec);
            if (!write_file(path, data)) {
                out.error = "can't write " + path;
                return out;
            }
        }
        out.script = join(profileDir, e.entry);
    }
    out.files = (int)files.files.size();
    const std::string fontDir = join(base, "fonts");
    for (const auto& [name, data] : files.fonts) {
        const std::string path = join(fontDir, name);
        if (fs::exists(fs_path(path), ec)) continue;
        fs::create_directories(fs_path(fontDir), ec);
        if (write_file(path, data)) ++out.fonts;
    }
    return out;
}

DropInstall classify_install_drop(const std::vector<std::string>& paths) {
    if (paths.size() != 1) return {};
    const std::string& p = paths.front();
    const auto dot = p.find_last_of('.');
    const auto slash = p.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
    std::string ext = p.substr(dot + 1);
    for (char& c : ext) c = (char)std::tolower((unsigned char)c);
    if (ext == "js") return { DropInstall::Kind::Script, p };
    if (ext == "zip") return { DropInstall::Kind::Package, p };
    return {};
}

}
