#include "test.h"
#include "core/fs_util.h"
#include "core/packages.h"
#include "miniz.h"

#include <filesystem>

using namespace jsp;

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

}

TEST("packages: a zip with package.json at the root or in one folder gives the id, name and files") {
    const std::string json = "{ \"id\": \"{A1B2-C3}\", \"name\": \"My \\\"pkg\\\"\", \"version\": \"1\" }";
    PackageZip p = read_package_zip(make_zip({ { "package.json", json }, { "main.js", "x" }, { "scripts/a.js", "y" } }));
    CHECK(p.error.empty());
    CHECK_EQ(p.id, std::string("{A1B2-C3}"));
    CHECK_EQ(p.name, std::string("My \"pkg\""));
    CHECK_EQ(p.files.size(), (size_t)3);
    p = read_package_zip(make_zip({ { "{A1B2-C3}/package.json", json }, { "{A1B2-C3}/main.js", "x" }, { "readme.txt", "outside" } }));
    CHECK(p.error.empty());
    CHECK_EQ(p.files.size(), (size_t)2);
    CHECK(p.files[1].first == "main.js" || p.files[0].first == "main.js");
}

TEST("packages: unsafe paths, a bad id, no package.json or a non-zip are refused") {
    CHECK(read_package_zip(make_zip({ { "package.json", "{\"id\":\"ok\"}" }, { "../evil.js", "x" } })).error.find("unsafe") != std::string::npos);
    CHECK(read_package_zip(make_zip({ { "package.json", "{\"id\":\"ok\"}" }, { "a/../../evil.js", "x" } })).error.find("unsafe") != std::string::npos);
    CHECK(read_package_zip(make_zip({ { "package.json", "{\"id\":\"../up\"}" } })).error.find("invalid id") != std::string::npos);
    CHECK(read_package_zip(make_zip({ { "package.json", "{\"name\":\"x\"}" } })).error.find("no id") != std::string::npos);
    CHECK(read_package_zip(make_zip({ { "main.js", "x" } })).error.find("no package.json") != std::string::npos);
    CHECK_EQ(read_package_zip("not a zip").error, std::string("not a zip file"));
    CHECK(!valid_package_id("a/b"));
    CHECK(valid_package_id("{12345678-ABCD-1234-ABCD-1234567890AB}"));
}

TEST("packages: install replaces the old copy, and a package zips back to the same files") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "jsp_packages_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "pkg1");
    write_file(fs_utf8(dir / "pkg1" / "stale.js"), "old");
    PackageZip p = read_package_zip(make_zip({ { "package.json", "{\"id\":\"pkg1\"}" }, { "main.js", "new" }, { "assets/img.txt", "i" } }));
    std::string error;
    CHECK(install_package(p, fs_utf8(dir), error));
    CHECK(!fs::exists(dir / "pkg1" / "stale.js"));
    CHECK_EQ(read_file(fs_utf8(dir / "pkg1" / "main.js")), std::string("new"));
    CHECK_EQ(read_file(fs_utf8(dir / "pkg1" / "assets" / "img.txt")), std::string("i"));
    CHECK(!fs::exists(dir / ".pkg1.partial"));
    std::string zip;
    CHECK(zip_package(fs_utf8(dir / "pkg1"), zip, error));
    PackageZip back = read_package_zip(zip);
    CHECK(back.error.empty());
    CHECK_EQ(back.id, std::string("pkg1"));
    CHECK_EQ(back.files.size(), (size_t)3);
    CHECK(!zip_package(fs_utf8(dir), zip, error));
    fs::remove_all(dir);
}
