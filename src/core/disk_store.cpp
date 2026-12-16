#include "disk_store.h"
#include "fs_util.h"
#include "js_api_util.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <vector>

namespace jsp {

DiskStore::DiskStore(std::string dir, std::string extension, std::size_t files)
    : m_dir(std::move(dir)), m_extension(std::move(extension)), m_files(std::max<std::size_t>(1, files)) {}

std::string DiskStore::file_for(const std::string& key) const {
    if (m_dir.empty()) return {};
    char name[40];
    std::snprintf(name, sizeof name, "%016llx", fnv1a(key));
    return fs_utf8(fs_path(m_dir) / (name + m_extension));
}

bool DiskStore::read(const std::string& key, std::string& payload) const {
    const std::string file = file_for(key);
    if (file.empty()) return false;
    std::string bytes = read_file(file);
    if (bytes.size() <= key.size() || bytes.compare(0, key.size(), key) != 0 || bytes[key.size()] != '\n') return false;
    std::error_code ec;
    std::filesystem::last_write_time(fs_path(file), std::filesystem::file_time_type::clock::now(), ec);
    payload = bytes.substr(key.size() + 1);
    return true;
}

void DiskStore::write(const std::string& key, const std::string& payload) {
    const std::string file = file_for(key);
    if (file.empty() || key.find('\n') != std::string::npos) return;
    std::error_code ec;
    std::filesystem::create_directories(fs_path(m_dir), ec);
    const std::string temp = file + ".tmp";
    if (!write_file(temp, key + "\n" + payload)) return;
    std::filesystem::rename(fs_path(temp), fs_path(file), ec);
    if (ec) std::filesystem::remove(fs_path(temp), ec);
    if (m_writes++ % std::max<std::size_t>(1, m_files / 10) == 0) prune();
}

void DiskStore::prune() {
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(fs_path(m_dir), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (fs_utf8(it->path().extension()) != m_extension) continue;
        std::error_code e2;
        found.emplace_back(it->last_write_time(e2), it->path());
    }
    if (found.size() <= m_files) return;
    std::sort(found.begin(), found.end());
    for (std::size_t i = 0; i < found.size() - m_files; ++i) std::filesystem::remove(found[i].second, ec);
}

}
