#include "script_helpers.h"
#include "fs_util.h"
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"
#include <algorithm>
#include <cstring>

namespace jsp {

namespace {

struct Md5 {
    uint32_t a = 0x67452301, b = 0xefcdab89, c = 0x98badcfe, d = 0x10325476;

    static uint32_t rotl(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

    void block(const unsigned char* p) {
        static const uint32_t k[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
        };
        static const int r[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9,
                                   14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                   4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };
        uint32_t m[16];
        for (int i = 0; i < 16; ++i)
            m[i] = (uint32_t)p[i * 4] | (uint32_t)p[i * 4 + 1] << 8 | (uint32_t)p[i * 4 + 2] << 16 | (uint32_t)p[i * 4 + 3] << 24;
        uint32_t A = a, B = b, C = c, D = d;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16) f = (B & C) | (~B & D), g = i;
            else if (i < 32) f = (D & B) | (~D & C), g = (5 * i + 1) % 16;
            else if (i < 48) f = B ^ C ^ D, g = (3 * i + 5) % 16;
            else f = C ^ (B | ~D), g = (7 * i) % 16;
            const uint32_t t = D;
            D = C;
            C = B;
            B = B + rotl(A + f + k[i] + m[g], r[i]);
            A = t;
        }
        a += A, b += B, c += C, d += D;
    }
};

uint16_t be16(std::string_view s, size_t at) {
    return at + 2 <= s.size() ? (uint16_t)((unsigned char)s[at] << 8 | (unsigned char)s[at + 1]) : 0;
}

uint32_t be32(std::string_view s, size_t at) { return (uint32_t)be16(s, at) << 16 | be16(s, at + 2); }

void put_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) out += (char)(0xC0 | cp >> 6), out += (char)(0x80 | (cp & 0x3F));
    else if (cp < 0x10000) out += (char)(0xE0 | cp >> 12), out += (char)(0x80 | (cp >> 6 & 0x3F)), out += (char)(0x80 | (cp & 0x3F));
    else
        out += (char)(0xF0 | cp >> 18), out += (char)(0x80 | (cp >> 12 & 0x3F)), out += (char)(0x80 | (cp >> 6 & 0x3F)),
            out += (char)(0x80 | (cp & 0x3F));
}

std::string utf16be(std::string_view s) {
    std::string out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) {
        uint32_t cp = be16(s, i);
        if (cp >= 0xD800 && cp < 0xDC00 && i + 3 < s.size()) {
            const uint32_t lo = be16(s, i + 2);
            if (lo >= 0xDC00 && lo < 0xE000) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        put_utf8(out, cp);
    }
    return out;
}

std::string_view name_table(std::string_view file, size_t face) {
    const uint16_t tables = be16(file, face + 4);
    for (uint16_t t = 0; t < tables; ++t) {
        const size_t rec = face + 12 + (size_t)t * 16;
        if (rec + 16 > file.size()) return {};
        if (file.substr(rec, 4) == "name") {
            const size_t at = be32(file, rec + 8), length = be32(file, rec + 12);
            if (!at || at + 6 > file.size() || length > file.size() - at) return {};
            return file.substr(at, length);
        }
    }
    return {};
}

std::string english_name(std::string_view table, uint16_t id) {
    const uint16_t count = be16(table, 2), strings = be16(table, 4);
    std::string mac;
    for (uint16_t i = 0; i < count; ++i) {
        const size_t rec = 6 + (size_t)i * 12;
        if (rec + 12 > table.size()) break;
        const uint16_t platform = be16(table, rec), language = be16(table, rec + 4), nameId = be16(table, rec + 6);
        const size_t len = be16(table, rec + 8), at = (size_t)strings + be16(table, rec + 10);
        if (nameId != id || at + len > table.size()) continue;
        if (platform == 3 && language == 0x409) return utf16be(table.substr(at, len));
        if (platform == 1 && language == 0 && mac.empty())
            for (char ch : table.substr(at, len)) put_utf8(mac, (unsigned char)ch);
    }
    return mac;
}

std::vector<size_t> face_offsets(std::string_view file) {
    if (file.substr(0, 4) != "ttcf") return { 0 };
    std::vector<size_t> out;
    const uint32_t faces = be32(file, 8);
    for (uint32_t f = 0; f < faces && f < 256; ++f) out.push_back(be32(file, 12 + (size_t)f * 4));
    return out;
}

void face_names(std::string_view file, size_t face, std::vector<std::string>& out) {
    const uint16_t tables = be16(file, face + 4);
    size_t name = 0, length = 0;
    for (uint16_t t = 0; t < tables; ++t) {
        const size_t rec = face + 12 + (size_t)t * 16;
        if (rec + 16 > file.size()) return;
        if (file.substr(rec, 4) == "name") {
            name = be32(file, rec + 8);
            length = be32(file, rec + 12);
            break;
        }
    }
    if (!name || name + 6 > file.size() || length > file.size() - name) return;
    const std::string_view table = file.substr(name, length);
    const uint16_t count = be16(table, 2), strings = be16(table, 4);
    for (uint16_t id : { 1, 16, 4 }) {
        for (uint16_t i = 0; i < count; ++i) {
            const size_t rec = 6 + (size_t)i * 12;
            if (rec + 12 > table.size()) break;
            const uint16_t platform = be16(table, rec), language = be16(table, rec + 4), nameId = be16(table, rec + 6);
            const size_t len = be16(table, rec + 8), at = (size_t)strings + be16(table, rec + 10);
            if (nameId != id || at + len > table.size()) continue;
            std::string text;
            if (platform == 3 && language == 0x409) text = utf16be(table.substr(at, len));
            else if (platform == 1 && language == 0)
                for (char ch : table.substr(at, len)) put_utf8(text, (unsigned char)ch);
            else continue;
            if (!text.empty() && std::find(out.begin(), out.end(), text) == out.end()) out.push_back(text);
        }
    }
}

}

std::string md5_hex(std::string_view bytes) {
    Md5 h;
    size_t i = 0;
    for (; i + 64 <= bytes.size(); i += 64) h.block(reinterpret_cast<const unsigned char*>(bytes.data()) + i);
    unsigned char tail[128] = {};
    const size_t rest = bytes.size() - i;
    std::memcpy(tail, bytes.data() + i, rest);
    tail[rest] = 0x80;
    const size_t n = rest < 56 ? 64 : 128;
    const uint64_t bits = (uint64_t)bytes.size() * 8;
    for (int b = 0; b < 8; ++b) tail[n - 8 + b] = (unsigned char)(bits >> (8 * b));
    h.block(tail);
    if (n == 128) h.block(tail + 64);
    static const char hex[] = "0123456789abcdef";
    std::string out;
    for (uint32_t w : { h.a, h.b, h.c, h.d })
        for (int b = 0; b < 4; ++b) {
            const unsigned v = w >> (8 * b) & 0xFF;
            out += hex[v >> 4];
            out += hex[v & 15];
        }
    return out;
}

uint32_t crc32(std::string_view bytes) {
    return (uint32_t)mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
}

std::string low_bytes(std::string_view utf8) {
    std::string out;
    for (size_t i = 0; i < utf8.size();) {
        const unsigned char c = (unsigned char)utf8[i];
        const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        uint32_t cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
        for (int k = 1; k < n && i + k < utf8.size(); ++k) cp = cp << 6 | ((unsigned char)utf8[i + k] & 0x3F);
        i += n;
        out += (char)(cp & 0xFF);
        if (cp >= 0x10000) out += (char)((0xDC00 | ((cp - 0x10000) & 0x3FF)) & 0xFF);
    }
    return out;
}

std::vector<std::string> font_families(std::string_view file) {
    std::vector<std::string> out;
    if (file.size() < 12) return out;
    for (size_t face : face_offsets(file)) face_names(file, face, out);
    return out;
}

std::vector<FontFace> font_faces(std::string_view file) {
    std::vector<FontFace> out;
    if (file.size() < 12) return out;
    for (size_t face : face_offsets(file)) {
        const std::string_view table = name_table(file, face);
        if (table.empty()) continue;
        FontFace f{ english_name(table, 1), english_name(table, 2), english_name(table, 6) };
        if (!f.family.empty() && !f.postscript.empty()) out.push_back(std::move(f));
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> font_aliases(std::string_view file) {
    std::vector<FontFace> faces = font_faces(file);
    std::stable_partition(faces.begin(), faces.end(), [](const FontFace& f) { return f.subfamily == "Regular"; });
    std::vector<std::pair<std::string, std::string>> out;
    for (const FontFace& f : faces) out.emplace_back(f.family, f.postscript);
    return out;
}

FolderSize folder_size(const std::string& path) {
    namespace fs = std::filesystem;
    FolderSize out;
    std::error_code ec;
    const fs::path root = fs_path(path);
    if (!fs::is_directory(root, ec)) {
        out.error = "not a folder: " + path;
        return out;
    }
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    if (ec) {
        out.error = ec.message();
        return out;
    }
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        std::error_code e2;
        if (it->is_symlink(e2)) {
            if (it->is_directory(e2)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(e2)) {
            const auto n = it->file_size(e2);
            if (!e2) out.bytes += (double)n;
        }
    }
    out.ok = !ec;
    if (ec) out.error = ec.message();
    return out;
}

}
