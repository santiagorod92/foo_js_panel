#pragma once
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace jsp {

#ifdef _WIN32
constexpr char kPathSep = '\\';
#else
constexpr char kPathSep = '/';
#endif

inline unsigned long long tick_ms() {
    return (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline std::filesystem::path fs_path(const std::string& utf8) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

inline std::string fs_utf8(const std::filesystem::path& p) {
    std::u8string s = p.u8string();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

inline bool same_file(const std::string& a, const std::string& b) {
    std::error_code ec;
    return std::filesystem::equivalent(fs_path(a), fs_path(b), ec);
}

inline bool is_under(const std::string& path, const std::string& root) {
    if (root.empty()) return false;
    std::error_code ec;
    const auto rel = std::filesystem::relative(fs_path(path), fs_path(root), ec);
    return !ec && !rel.empty() && *rel.begin() != std::filesystem::path("..");
}

inline FILE* fs_open(const std::string& utf8, const char* mode) {
#ifdef _WIN32
    std::wstring m(mode, mode + strlen(mode));
    return _wfopen(fs_path(utf8).c_str(), m.c_str());
#else
    return fopen(utf8.c_str(), mode);
#endif
}

inline std::string read_file(const std::string& utf8) {
    FILE* f = fs_open(utf8, "rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::string s(n > 0 ? (size_t)n : 0, '\0');
    if (n > 0) s.resize(fread(&s[0], 1, (size_t)n, f));
    fclose(f);
    return s;
}

inline bool write_file(const std::string& utf8, const std::string& data) {
    FILE* f = fs_open(utf8, "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    fclose(f);
    return ok;
}

inline std::string file_stamp(const std::string& utf8) {
    std::error_code ec;
    const auto p = fs_path(utf8);
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return {};
    const auto mtime = std::filesystem::last_write_time(p, ec);
    if (ec) return {};
    return std::to_string((unsigned long long)size) + "|" + std::to_string((long long)mtime.time_since_epoch().count());
}

}
