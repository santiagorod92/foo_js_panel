#include "test.h"
#include "fake_host.h"
#include "core/script_helpers.h"
#include <filesystem>
#include <fstream>

using jsp::JsEngine;
namespace fs = std::filesystem;

namespace {

void be16(std::string& s, unsigned v) {
    s += (char)(v >> 8);
    s += (char)(v & 0xFF);
}

void be32(std::string& s, unsigned v) {
    be16(s, v >> 16);
    be16(s, v & 0xFFFF);
}

std::string utf16be(const std::string& ascii) {
    std::string out;
    for (char c : ascii) be16(out, (unsigned char)c);
    return out;
}

std::string font_with_names(const std::vector<std::pair<unsigned, std::string>>& names) {
    std::string strings, records;
    for (const auto& [id, text] : names) {
        const std::string u = utf16be(text);
        be16(records, 3), be16(records, 1), be16(records, 0x409), be16(records, id);
        be16(records, (unsigned)u.size()), be16(records, (unsigned)strings.size());
        strings += u;
    }
    std::string table;
    be16(table, 0), be16(table, (unsigned)names.size()), be16(table, 6 + (unsigned)records.size());
    table += records + strings;
    std::string font;
    be32(font, 0x00010000), be16(font, 1), be16(font, 16), be16(font, 0), be16(font, 0);
    font += "name";
    be32(font, 0), be32(font, 28), be32(font, (unsigned)table.size());
    return font + table;
}

}

TEST("script helpers: MD5 and CRC32 match the reference values") {
    CHECK_EQ(jsp::md5_hex(""), std::string("d41d8cd98f00b204e9800998ecf8427e"));
    CHECK_EQ(jsp::md5_hex("The quick brown fox jumps over the lazy dog"), std::string("9e107d9d372bb6826bd81d3542a419d6"));
    CHECK_EQ(jsp::md5_hex(std::string(60, 'a')), std::string("cc7ed669cf88f201c3297c6a91e1d18d"));
    CHECK_EQ(jsp::crc32("123456789"), 0xCBF43926u);
    CHECK_EQ(jsp::low_bytes("A\xC3\xA9"), std::string("A\xE9"));
}

TEST("script helpers: font family names come from the name table") {
    const std::string font = font_with_names({ { 4, "Test Sans Bold" }, { 1, "Test Sans" }, { 2, "Bold" }, { 16, "Test Sans" } });
    CHECK(jsp::font_families(font) == (std::vector<std::string>{ "Test Sans", "Test Sans Bold" }));
    std::string ttc = "ttcf";
    be32(ttc, 0x00010000), be32(ttc, 1), be32(ttc, 16);
    std::string face = font_with_names({ { 1, "Inner" } });
    std::string shifted = face;
    const unsigned offset = 28 + 16;
    shifted[20] = (char)(offset >> 24), shifted[21] = (char)(offset >> 16), shifted[22] = (char)(offset >> 8), shifted[23] = (char)offset;
    CHECK(jsp::font_families(ttc + shifted) == std::vector<std::string>{ "Inner" });
    CHECK(jsp::font_families("not a font").empty());
    CHECK(jsp::font_families("").empty());
}

TEST("script helpers: a face's legacy family maps to its PostScript name, Regular first") {
    const std::string bold = font_with_names({ { 1, "Brand Pro 65 Md" }, { 2, "Bold" }, { 6, "BrandPro-MdBold" } });
    const std::string regular = font_with_names({ { 1, "Brand Pro 65 Md" }, { 2, "Regular" }, { 6, "BrandPro-Md" }, { 16, "Brand Pro" } });
    const auto faces = jsp::font_faces(regular);
    CHECK_EQ(faces.size(), (size_t)1);
    CHECK_EQ(faces[0].family, std::string("Brand Pro 65 Md"));
    CHECK_EQ(faces[0].postscript, std::string("BrandPro-Md"));
    CHECK(jsp::font_aliases(bold) == (std::vector<std::pair<std::string, std::string>>{ { "Brand Pro 65 Md", "BrandPro-MdBold" } }));
    CHECK(jsp::font_faces(font_with_names({ { 1, "No PostScript" } })).empty());
    CHECK(jsp::font_faces("short").empty());
}

TEST("script helpers: folder size adds up the files below it") {
    const fs::path dir = fs::temp_directory_path() / "jsp_folder_size_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "sub");
    std::ofstream(dir / "a.bin", std::ios::binary) << std::string(100, 'x');
    std::ofstream(dir / "sub" / "b.bin", std::ios::binary) << std::string(23, 'y');
    const jsp::FolderSize r = jsp::folder_size(dir.string());
    CHECK(r.ok);
    CHECK_EQ(r.bytes, 123.0);
    CHECK(!jsp::folder_size((dir / "nope").string()).ok);
    fs::remove_all(dir);
}

TEST("engine: JSplitter's utils extras for regorxxx's scripts") {
    const fs::path dir = fs::temp_directory_path() / "jsp_jsplitter_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "fonts");
    std::ofstream(dir / "fonts" / "icons.ttf", std::ios::binary) << font_with_names({ { 1, "Icon Font" } });
    std::ofstream(dir / "data.bin", std::ios::binary) << std::string(42, 'z');
    t::FakeHost host;
    host.hasFocus = true;
    JsEngine e(host);
    const std::string script = (dir / "main.js").string();
    CHECK(e.load("var out = [];\n"
                 "out.push(JSON.stringify(utils.LoadFont('fonts/icons.ttf')), utils.LoadFont('fonts/none.ttf'));\n"
                 "out.push(utils.MD5('abc'), utils.CRC32('123456789'), utils.CRC32('\\u00e9', false), typeof utils.IsOS64Bit, window.IsFocused);\n"
                 "var id = utils.GetFolderSizeAsync('" + dir.generic_string() + "'), got = [];\n"
                 "function on_get_folder_size_done(task, ok, size, err) { got.push(task === id, ok, size, err); }\n"
                 "utils.GetFolderSizeAsyncV2('" + dir.generic_string() + "').then(n => got.push(n));\n"
                 "utils.GetFolderSizeAsyncV2('" + (dir / "nope").generic_string() + "').catch(m => got.push(typeof m));\n",
                 script));
    if (e.failed()) printf("%s\n", e.error().c_str());
    CHECK(e.load("console.log(out.join('|')); console.log(got.join('|'));", (dir / "check.js").string()));
    CHECK_EQ(host.console_lines[host.console_lines.size() - 2],
             std::string("[\"Icon Font\"]||900150983cd24fb0d6963f7d28e17f72|3421780262|198489425|boolean|true"));
    const std::string size = std::to_string(42 + (int)fs::file_size(dir / "fonts" / "icons.ttf"));
    CHECK_EQ(host.console_lines.back(), size + "|string|true|true|" + size + "|");
    CHECK_EQ(host.fonts.size(), (size_t)1);
    CHECK(e.missing_api().empty());
    fs::remove_all(dir);
}

TEST("engine: names a script defines itself after probing for them aren't reported missing") {
    t::FakeHost host;
    JsEngine e(host);
    CHECK(e.load("if (!window.Bugs) window.Bugs = {};\n"
                 "if (!window.PanelName) Object.defineProperty(window, 'PanelName', { value: 'x' });\n"
                 "if (!utils.NoSuchHelper) utils.NoSuchHelper = () => 1;\n"
                 "var still = fb.NoSuchThing;\n"
                 "function on_paint(gr) { if (!gr.Extended) gr.Extended = {}; }",
                 "/s/probe.js"));
    if (e.failed()) printf("%s\n", e.error().c_str());
    CHECK(e.missing_api() == std::vector<std::string>{ "fb.NoSuchThing" });
    CHECK(host.reportedMissing == std::vector<std::string>{ "fb.NoSuchThing" });
}

TEST("engine: window.IsUnload turns true for on_script_unload") {
    t::FakeHost host;
    {
        JsEngine e(host);
        CHECK(e.load("console.log(window.IsUnload); function on_script_unload() { console.log(window.IsUnload); }", "/s/unload.js"));
    }
    CHECK(host.console_lines == (std::vector<std::string>{ "false", "true" }));
}

TEST("theme patches: regorxxx's host check takes JS Panel for Spider Monkey Panel") {
    const std::string src = "function isCompatible(v, target) {\n\tconst hostMatch = target === window.Parent;\n\treturn hostMatch;\n}\n"
                            "console.log(isCompatible('1.6.1', 'foo_spider_monkey_panel'), isCompatible('3.6.1', 'foo_uie_jsplitter'));";
    t::FakeHost host;
    host.files["/x/helpers/helpers_xxx_prototypes_smp.js"] = src;
    JsEngine e(host);
    CHECK(e.load("include('helpers/helpers_xxx_prototypes_smp.js');", "/x/main.js"));
    if (e.failed()) printf("%s\n", e.error().c_str());
    CHECK_EQ(host.console_lines.back(), std::string("true false"));
}
