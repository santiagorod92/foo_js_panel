#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jsp {

std::string md5_hex(std::string_view bytes);
uint32_t crc32(std::string_view bytes);
std::string low_bytes(std::string_view utf8);
std::vector<std::string> font_families(std::string_view file);

struct FontFace {
    std::string family, subfamily, postscript;
};
std::vector<FontFace> font_faces(std::string_view file);
std::vector<std::pair<std::string, std::string>> font_aliases(std::string_view file);

struct FolderSize {
    bool ok = false;
    double bytes = 0;
    std::string error;
};
FolderSize folder_size(const std::string& path);

}
