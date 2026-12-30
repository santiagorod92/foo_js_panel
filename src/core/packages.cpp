#include "packages.h"
#include "fs_util.h"
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

namespace jsp {

namespace {

constexpr mz_uint kMaxEntries = 20000;
constexpr unsigned long long kMaxBytes = 512ull << 20;

bool safe_relative(const std::string& rel) {
    if (rel.empty() || rel[0] == '/' || rel.find(':') != std::string::npos) return false;
    size_t start = 0;
    while (start <= rel.size()) {
        const size_t end = std::min(rel.find('/', start), rel.size());
        const std::string part = rel.substr(start, end - start);
        if (part == "..") return false;
        start = end + 1;
    }
    return true;
}

}

bool valid_package_id(const std::string& id) {
    if (id.empty() || id.size() > 128 || id == "." || id == "..") return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) || c == '{' || c == '}' || c == '-' || c == '_' || c == '.'; });
}

std::string package_json_field(const std::string& json, const std::string& key) {
    const std::string quoted = "\"" + key + "\"";
    for (size_t at = json.find(quoted); at != std::string::npos; at = json.find(quoted, at + 1)) {
        size_t i = json.find_first_not_of(" \t\r\n", at + quoted.size());
        if (i == std::string::npos || json[i] != ':') continue;
        i = json.find_first_not_of(" \t\r\n", i + 1);
        if (i == std::string::npos || json[i] != '"') continue;
        std::string out;
        for (++i; i < json.size() && json[i] != '"'; ++i) {
            if (json[i] == '\\' && i + 1 < json.size()) {
                const char e = json[++i];
                out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
            } else out += json[i];
        }
        return out;
    }
    return {};
}

ZipFolder read_zip_folder(const std::string& zip, const std::string& marker) {
    ZipFolder out;
    mz_zip_archive z{};
    if (!mz_zip_reader_init_mem(&z, zip.data(), zip.size(), 0)) {
        out.error = "not a zip file";
        return out;
    }
    const mz_uint count = mz_zip_reader_get_num_files(&z);
    const std::string tail = "/" + marker;
    bool found = false;
    for (mz_uint i = 0; i < count && i < kMaxEntries; ++i) {
        char name[1024];
        mz_zip_reader_get_filename(&z, i, name, sizeof name);
        std::string n = name;
        std::replace(n.begin(), n.end(), '\\', '/');
        if (n == marker || (n.size() > tail.size() && n.compare(n.size() - tail.size(), tail.size(), tail) == 0)) {
            const std::string dir = n.substr(0, n.size() - marker.size());
            if (!found || dir.size() < out.prefix.size()) out.prefix = dir;
            found = true;
        }
    }
    if (!found) out.error = "the zip has no " + marker;
    else if (count > kMaxEntries) out.error = "the zip has too many files";
    unsigned long long total = 0;
    for (mz_uint i = 0; out.error.empty() && i < count; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_is_directory) continue;
        std::string n = st.m_filename;
        std::replace(n.begin(), n.end(), '\\', '/');
        if (n.compare(0, out.prefix.size(), out.prefix) != 0) continue;
        const std::string rel = n.substr(out.prefix.size());
        if (!safe_relative(rel)) {
            out.error = "unsafe path in the zip: " + n;
            break;
        }
        total += st.m_uncomp_size;
        if (total > kMaxBytes) {
            out.error = "the zip is too large";
            break;
        }
        size_t size = 0;
        void* data = mz_zip_reader_extract_to_heap(&z, i, &size, 0);
        if (!data) {
            out.error = "can't unpack " + n;
            break;
        }
        out.files.emplace_back(rel, std::string(static_cast<const char*>(data), size));
        mz_free(data);
    }
    mz_zip_reader_end(&z);
    if (!out.error.empty()) out.files.clear();
    return out;
}

PackageZip read_package_zip(const std::string& zip) {
    PackageZip pkg;
    ZipFolder folder = read_zip_folder(zip, "package.json");
    if (!folder.error.empty()) {
        pkg.error = folder.error == "the zip is too large" ? "the package is too large" : folder.error;
        return pkg;
    }
    pkg.files = std::move(folder.files);
    for (const auto& [rel, data] : pkg.files)
        if (rel == "package.json") {
            pkg.id = package_json_field(data, "id");
            pkg.name = package_json_field(data, "name");
        }
    if (!valid_package_id(pkg.id)) {
        pkg.error = pkg.id.empty() ? "package.json has no id" : "package.json has an invalid id: " + pkg.id;
        pkg.files.clear();
    }
    return pkg;
}

bool install_folder(const std::vector<std::pair<std::string, std::string>>& files, const std::string& parentDir, const std::string& name,
                    std::string& error, bool keepOld) {
    namespace fs = std::filesystem;
    if (!valid_package_id(name) || files.empty()) {
        error = "nothing to install";
        return false;
    }
    std::error_code ec;
    const fs::path root = fs_path(parentDir), target = root / fs_path(name), temp = root / fs_path("." + name + ".partial"),
                   old = root / fs_path("." + name + ".old");
    fs::remove_all(temp, ec);
    fs::create_directories(temp, ec);
    for (const auto& [rel, data] : files) {
        const fs::path file = (temp / fs_path(rel)).lexically_normal();
        fs::create_directories(file.parent_path(), ec);
        if (!write_file(fs_utf8(file), data)) {
            error = "can't write " + fs_utf8(file);
            fs::remove_all(temp, ec);
            return false;
        }
    }
    if (keepOld && fs::exists(fs::symlink_status(target, ec))) {
        fs::remove_all(old, ec);
        fs::rename(target, old, ec);
    } else {
        fs::remove_all(target, ec);
    }
    fs::rename(temp, target, ec);
    if (ec) {
        error = "can't move the files into " + fs_utf8(target) + ": " + ec.message();
        fs::remove_all(temp, ec);
        return false;
    }
    return true;
}

bool install_package(const PackageZip& pkg, const std::string& packagesDir, std::string& error) {
    if (!valid_package_id(pkg.id)) {
        error = "nothing to install";
        return false;
    }
    return install_folder(pkg.files, packagesDir, pkg.id, error);
}

std::string template_name(const std::string& zipPath, const std::string& prefix) {
    std::string name = prefix;
    while (!name.empty() && name.back() == '/') name.pop_back();
    if (name.find('/') != std::string::npos) name = name.substr(name.rfind('/') + 1);
    if (name.empty()) {
        name = fs_utf8(fs_path(zipPath).stem());
        for (;;) {
            const size_t dash = name.find_last_of("-_ ");
            if (dash == std::string::npos || dash == 0) break;
            std::string last = name.substr(dash + 1);
            if (!last.empty() && (last[0] == 'v' || last[0] == 'V')) last.erase(0, 1);
            const bool version = !last.empty() && std::all_of(last.begin(), last.end(), [](unsigned char c) { return std::isdigit(c) || c == '.'; });
            std::string lowered = last;
            for (char& c : lowered) c = (char)std::tolower((unsigned char)c);
            if (!version && lowered != "theme" && lowered != "template" && lowered != "webview") break;
            name.resize(dash);
        }
    }
    std::string out;
    for (unsigned char c : name) out += std::isalnum(c) || c == '-' || c == '_' || c == '.' ? (char)c : '-';
    while (!out.empty() && (out.front() == '.' || out.front() == '-')) out.erase(0, 1);
    return valid_package_id(out) ? out : std::string("template");
}

bool zip_package(const std::string& packageDir, std::string& zip, std::string& error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs_path(packageDir);
    if (!fs::is_regular_file(root / "package.json", ec)) {
        error = "no package.json in " + packageDir;
        return false;
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec)) files.push_back(it->path());
    std::sort(files.begin(), files.end());
    mz_zip_archive z{};
    if (!mz_zip_writer_init_heap(&z, 0, 0)) {
        error = "can't start the zip";
        return false;
    }
    bool ok = true;
    for (const fs::path& f : files) {
        const std::u8string generic = f.lexically_relative(root).generic_u8string();
        const std::string rel(reinterpret_cast<const char*>(generic.data()), generic.size()), data = read_file(fs_utf8(f));
        if (!mz_zip_writer_add_mem(&z, rel.c_str(), data.data(), data.size(), MZ_DEFAULT_LEVEL)) {
            error = "can't add " + rel;
            ok = false;
            break;
        }
    }
    void* buf = nullptr;
    size_t size = 0;
    if (ok && mz_zip_writer_finalize_heap_archive(&z, &buf, &size)) {
        zip.assign(static_cast<const char*>(buf), size);
        mz_free(buf);
    } else if (ok) {
        error = "can't finish the zip";
        ok = false;
    }
    mz_zip_writer_end(&z);
    return ok;
}

}
