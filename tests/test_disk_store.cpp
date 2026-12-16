#include "test.h"
#include "core/disk_store.h"
#include "core/fs_util.h"

#include <filesystem>
#include <string>

using namespace jsp;

namespace {

std::string store_dir(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return dir.string();
}

int files_with(const std::string& dir, const char* ext) {
    int n = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir)) n += e.path().extension() == ext;
    return n;
}

}

TEST("disk store: a payload comes back by its key, another key or a newline key finds nothing") {
    const std::string dir = store_dir("jsp-disk-store");
    DiskStore s(dir, ".bin", 10);
    s.write("a|1", std::string("x\ny\0z", 5));
    std::string got;
    CHECK(s.read("a|1", got));
    CHECK_EQ(got, std::string("x\ny\0z", 5));
    CHECK(!s.read("a|2", got));
    s.write("bad\nkey", "p");
    CHECK(!s.read("bad\nkey", got));
    CHECK_EQ(files_with(dir, ".bin"), 1);
    std::filesystem::remove_all(dir);
}

TEST("disk store: a file whose first line is another key is a miss") {
    const std::string dir = store_dir("jsp-disk-store-collide");
    DiskStore s(dir, ".bin", 10);
    s.write("k", "v");
    CHECK(write_file(s.file_for("k"), "other\nv"));
    std::string got;
    CHECK(!s.read("k", got));
    std::filesystem::remove_all(dir);
}

TEST("disk store: the folder is pruned back to the newest N files of its extension") {
    const std::string dir = store_dir("jsp-disk-store-prune");
    DiskStore s(dir, ".bin", 3);
    std::filesystem::create_directories(dir);
    CHECK(write_file((std::filesystem::path(dir) / "keep.txt").string(), "x"));
    for (int i = 0; i < 6; ++i) s.write("k" + std::to_string(i), "v");
    CHECK(files_with(dir, ".bin") <= 3);
    CHECK_EQ(files_with(dir, ".txt"), 1);
    std::string got;
    CHECK(s.read("k5", got));
    std::filesystem::remove_all(dir);
}
