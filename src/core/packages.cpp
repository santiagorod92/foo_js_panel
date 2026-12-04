#include "packages.h"
#include "fs_util.h"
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

PackageZip read_package_zip(const std::string& zip) {
    PackageZip pkg;
    mz_zip_archive z{};
    if (!mz_zip_reader_init_mem(&z, zip.data(), zip.size(), 0)) {
        pkg.error = "not a zip file";
        return pkg;
    }
    const mz_uint count = mz_zip_reader_get_num_files(&z);
    std::string prefix;
    bool found = false;
    for (mz_uint i = 0; i < count && i < kMaxEntries; ++i) {
        char name[1024];
        mz_zip_reader_get_filename(&z, i, name, sizeof name);
        std::string n = name;
        std::replace(n.begin(), n.end(), '\\', '/');
        if (n == "package.json" || (n.size() > 13 && n.compare(n.size() - 13, 13, "/package.json") == 0)) {
            const std::string dir = n.substr(0, n.size() - 12);
            if (!found || dir.size() < prefix.size()) prefix = dir;
            found = true;
        }
    }
    if (!found) pkg.error = "the zip has no package.json";
    else if (count > kMaxEntries) pkg.error = "the zip has too many files";
    unsigned long long total = 0;
    for (mz_uint i = 0; pkg.error.empty() && i < count; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_is_directory) continue;
        std::string n = st.m_filename;
        std::replace(n.begin(), n.end(), '\\', '/');
        if (n.compare(0, prefix.size(), prefix) != 0) continue;
        const std::string rel = n.substr(prefix.size());
        if (!safe_relative(rel)) {
            pkg.error = "unsafe path in the zip: " + n;
            break;
        }
        total += st.m_uncomp_size;
        if (total > kMaxBytes) {
            pkg.error = "the package is too large";
            break;
        }
        size_t size = 0;
        void* data = mz_zip_reader_extract_to_heap(&z, i, &size, 0);
        if (!data) {
            pkg.error = "can't unpack " + n;
            break;
        }
        pkg.files.emplace_back(rel, std::string(static_cast<const char*>(data), size));
        mz_free(data);
    }
    mz_zip_reader_end(&z);
    if (!pkg.error.empty()) {
        pkg.files.clear();
        return pkg;
    }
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

bool install_package(const PackageZip& pkg, const std::string& packagesDir, std::string& error) {
    namespace fs = std::filesystem;
    if (!valid_package_id(pkg.id) || pkg.files.empty()) {
        error = "nothing to install";
        return false;
    }
    std::error_code ec;
    const fs::path root = fs_path(packagesDir), target = root / fs_path(pkg.id), temp = root / fs_path("." + pkg.id + ".partial");
    fs::remove_all(temp, ec);
    fs::create_directories(temp, ec);
    for (const auto& [rel, data] : pkg.files) {
        const fs::path file = (temp / fs_path(rel)).lexically_normal();
        fs::create_directories(file.parent_path(), ec);
        if (!write_file(fs_utf8(file), data)) {
            error = "can't write " + fs_utf8(file);
            fs::remove_all(temp, ec);
            return false;
        }
    }
    fs::remove_all(target, ec);
    fs::rename(temp, target, ec);
    if (ec) {
        error = "can't move the package into " + fs_utf8(target) + ": " + ec.message();
        fs::remove_all(temp, ec);
        return false;
    }
    return true;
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
