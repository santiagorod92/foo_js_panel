#include "test.h"
#include "core/fs_util.h"
#include "core/script_catalog.h"
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

using namespace jsp;
namespace fs = std::filesystem;

namespace {

std::string make_zip(const std::vector<std::pair<std::string, std::string>>& files) {
    mz_zip_archive z{};
    mz_zip_writer_init_heap(&z, 0, 0);
    for (const auto& [name, data] : files) mz_zip_writer_add_mem(&z, name.c_str(), data.data(), data.size(), MZ_DEFAULT_LEVEL);
    void* buf = nullptr;
    size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&z, &buf, &size);
    std::string out(static_cast<const char*>(buf), size);
    mz_free(buf);
    mz_zip_writer_end(&z);
    return out;
}

const CatalogEntry& entry(const std::string& id) {
    for (const CatalogEntry& e : script_catalog())
        if (e.id == id) return e;
    static CatalogEntry none;
    return none;
}

std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

}

TEST("script catalog: every entry is pinned to the commit themes-check runs") {
    std::ifstream tsv("tests/themes.tsv");
    if (!tsv) return;
    std::map<std::string, std::pair<std::string, std::string>> pinned;
    std::string line;
    while (std::getline(tsv, line)) {
        std::istringstream cols(line);
        std::string name, repo, commit;
        std::getline(cols, name, '\t');
        std::getline(cols, repo, '\t');
        std::getline(cols, commit, '\t');
        pinned[name] = { repo, commit };
    }
    CHECK(!script_catalog().empty());
    for (const CatalogEntry& e : script_catalog()) {
        CHECK(pinned.count(e.id) == 1);
        CHECK_EQ(pinned[e.id].first, e.repo);
        CHECK_EQ(pinned[e.id].second, e.commit);
        CHECK_EQ(catalog_url(e), "https://codeload.github.com/" + e.repo + "/zip/" + e.commit);
    }
}

TEST("script catalog: a script unpacks below its top folder and installs into foo_js_panel/scripts") {
    const CatalogEntry& e = entry("library-tree");
    const std::string zip = make_zip({ { "Library-Tree-SMP-abc/library_tree.js", "main" },
                                       { "Library-Tree-SMP-abc/helpers/h.js", "helper" },
                                       { "Library-Tree-SMP-abc/fonts/Icons.ttf", "font" } });
    const CatalogFiles files = unpack_catalog_zip(e, zip, false);
    CHECK_EQ(files.error, std::string());
    CHECK_EQ(files.files.size(), (size_t)3);
    CHECK(files.fonts.empty());
    const fs::path profile = fs::temp_directory_path() / "jsp_catalog_script";
    fs::remove_all(profile);
    const CatalogInstall r = install_catalog(e, files, profile.string());
    CHECK_EQ(r.error, std::string());
    CHECK_EQ(fs_path(r.script), profile / "foo_js_panel" / "scripts" / "library-tree" / "library_tree.js");
    CHECK_EQ(slurp(profile / "foo_js_panel" / "scripts" / "library-tree" / "helpers" / "h.js"), std::string("helper"));
    CHECK_EQ(r.files, 3);
    fs::remove_all(profile);
}

TEST("script catalog: a profile theme merges into the profile and brings this platform's fonts") {
    const CatalogEntry& e = entry("georgia-reborn");
    const std::string top = "Georgia-ReBORN-abc/";
    const std::string zip = make_zip({ { top + "README.md", "readme" },
                                       { top + "profile/georgia-reborn/scripts/Base/gr-async-loader.js", "loader" },
                                       { top + "profile/georgia-reborn/fonts/Linux/Reborn-Symbols.ttf", "linux" },
                                       { top + "profile/georgia-reborn/fonts/Windows/Reborn-Symbols.otf", "windows" } });
    const CatalogFiles mac = unpack_catalog_zip(e, zip, false), win = unpack_catalog_zip(e, zip, true);
    CHECK_EQ(mac.files.size(), (size_t)3);
    CHECK(mac.fonts == (std::vector<std::pair<std::string, std::string>>{ { "Reborn-Symbols.ttf", "linux" } }));
    CHECK(win.fonts == (std::vector<std::pair<std::string, std::string>>{ { "Reborn-Symbols.otf", "windows" } }));
    const fs::path profile = fs::temp_directory_path() / "jsp_catalog_profile";
    fs::remove_all(profile);
    fs::create_directories(profile / "georgia-reborn" / "configs");
    std::ofstream(profile / "georgia-reborn" / "configs" / "mine.jsonc") << "keep";
    const CatalogInstall r = install_catalog(e, mac, profile.string());
    CHECK_EQ(r.error, std::string());
    CHECK_EQ(fs_path(r.script), profile / "georgia-reborn" / "scripts" / "Base" / "gr-async-loader.js");
    CHECK_EQ(slurp(profile / "georgia-reborn" / "configs" / "mine.jsonc"), std::string("keep"));
    CHECK_EQ(slurp(profile / "foo_js_panel" / "fonts" / "Reborn-Symbols.ttf"), std::string("linux"));
    CHECK_EQ(r.fonts, 1);
    CHECK(!fs::exists(profile / "README.md"));
    fs::remove_all(profile);
}

TEST("script catalog: a package installs by its package.json id") {
    const CatalogEntry& e = entry("find-and-play");
    const std::string zip = make_zip({ { "Find-and-Play-abc/package.json", "{\"id\": \"{F5E9D9EB-42AD-4A47-B8EE-C9877A8E7851}\", \"name\": \"Find & Play\"}" },
                                       { "Find-and-Play-abc/main.js", "main" } });
    const CatalogFiles files = unpack_catalog_zip(e, zip, true);
    CHECK_EQ(files.package, std::string("{F5E9D9EB-42AD-4A47-B8EE-C9877A8E7851}"));
    const fs::path profile = fs::temp_directory_path() / "jsp_catalog_package";
    fs::remove_all(profile);
    const CatalogInstall r = install_catalog(e, files, profile.string());
    CHECK_EQ(r.error, std::string());
    CHECK_EQ(fs_path(r.script), profile / "foo_js_panel" / "packages" / "{F5E9D9EB-42AD-4A47-B8EE-C9877A8E7851}" / "main.js");
    CHECK(!install_catalog(e, unpack_catalog_zip(e, "not a zip", true), profile.string()).error.empty());
    fs::remove_all(profile);
}

TEST("script catalog: a lone .js drop is a script install") {
    const DropInstall d = classify_install_drop({ "C:\\themes\\my panel.js" });
    CHECK(d.kind == DropInstall::Kind::Script);
    CHECK_EQ(d.path, std::string("C:\\themes\\my panel.js"));
}

TEST("script catalog: a lone .zip drop is a package install") {
    const DropInstall d = classify_install_drop({ "/Users/a/Downloads/Georgia.ZIP" });
    CHECK(d.kind == DropInstall::Kind::Package);
}

TEST("script catalog: other drops are not an install") {
    CHECK(classify_install_drop({}).kind == DropInstall::Kind::None);
    CHECK(classify_install_drop({ "a.js", "b.js" }).kind == DropInstall::Kind::None);
    CHECK(classify_install_drop({ "song.flac" }).kind == DropInstall::Kind::None);
    CHECK(classify_install_drop({ "/folder.zip/noext" }).kind == DropInstall::Kind::None);
    CHECK(classify_install_drop({ "README" }).kind == DropInstall::Kind::None);
}
