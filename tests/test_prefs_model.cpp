#include "test.h"
#include "core/fs_util.h"
#include "core/prefs_model.h"
#include <filesystem>

using namespace jsp;
namespace fs = std::filesystem;

namespace {

struct FakePrefs : PrefsBackend {
    PrefsSettings stored;
    int stores = 0;
    std::vector<std::string> installed;
    std::string root;
    std::vector<std::pair<std::string, std::vector<std::string>>> panels;
    std::string profileDir;
    std::vector<std::string> written;
    std::string token = "0123456789abcdef";
    int newTokens = 0;

    PrefsSettings load() override { return stored; }
    void store(const PrefsSettings& now, const PrefsSettings&) override {
        stored = now;
        ++stores;
        if (!now.webTemplate.empty()) root = now.webTemplate;
    }
    std::vector<std::string> templates() override { return installed; }
    std::string template_root() override { return root; }
    std::string cached_preview(const std::string& dir) override { return "cache/" + PrefsModel::preview_cache_name(dir); }
    std::vector<std::pair<std::string, std::vector<std::string>>> panel_files() override { return panels; }
    std::string profile() override { return profileDir; }
    std::string mcp_url() override { return "http://127.0.0.1:41750/mcp"; }
    std::string mcp_token() override { return token; }
    void mcp_new_token() override {
        token = "fedcba9876543210";
        ++newTokens;
    }
    bool read(const std::string& path, std::string& bytes) override {
        bytes = read_file(path);
        return true;
    }
    bool write(const std::string& path, const std::string& bytes) override {
        written.push_back(path);
        return write_file(path, bytes);
    }
};

fs::path fresh_dir(const char* name) {
    const fs::path dir = fs::temp_directory_path() / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string str(const fs::path& p) { return fs_utf8(p); }

}

TEST("prefs: template files list text files, index.html first, hidden folders skipped") {
    const fs::path dir = fresh_dir("jsp_prefs_files");
    fs::create_directories(dir / "js");
    fs::create_directories(dir / ".git");
    fs::create_directories(dir / "node_modules" / "x");
    for (const char* f : { "index.html", "app.css", "js/main.js", "js/logo.png", ".git/config.txt", "node_modules/x/a.js", "about.md" })
        write_file(str(dir / f), "x");
    const auto files = PrefsModel::template_files(str(dir));
    CHECK_EQ(files.size(), (size_t)4);
    if (files.size() == 4) {
        CHECK_EQ(files[0], std::string("index.html"));
        CHECK_EQ(files[1], std::string("about.md"));
        CHECK_EQ(files[2], std::string("app.css"));
        CHECK_EQ(files[3], std::string("js/main.js"));
    }
    CHECK(PrefsModel::is_text_file("A.JSON"));
    CHECK(!PrefsModel::is_text_file("cover.jpg"));
    CHECK(!PrefsModel::is_text_file("js.dir/readme"));
    fs::remove_all(dir);
}

TEST("prefs: settings apply only what changed, reset goes back to the defaults") {
    FakePrefs b;
    b.stored.hotReload = false;
    b.stored.verbose = true;
    PrefsModel m(b);
    m.load();
    CHECK(!m.changed());
    m.set_hot_reload(true);
    CHECK(m.changed());
    CHECK(m.apply().empty());
    CHECK_EQ(b.stores, 1);
    CHECK(b.stored.hotReload);
    CHECK(!m.changed());
    m.apply();
    CHECK_EQ(b.stores, 1);
    m.reset();
    CHECK(!m.pending().verbose);
    CHECK(m.pending().navidromeLibrary);
}

TEST("prefs: the default font is a face and a size in points, blank for foobar2000's") {
    struct FontPrefs : FakePrefs {
        std::string face = "Tahoma";
        std::string default_font_face() override { return face; }
        int default_font_size() override { return 9; }
    } b;
    PrefsModel m(b);
    m.load();
    CHECK_EQ(m.default_font_face(), std::string("Tahoma"));
    CHECK_EQ(m.default_font_size(), std::string("9"));
    CHECK_EQ(m.font_size_text(), std::string());
    m.set_font("  DejaVu Sans ", "12");
    CHECK(m.changed());
    CHECK(m.apply().empty());
    CHECK_EQ(b.stored.fontFace, std::string("DejaVu Sans"));
    CHECK_EQ(b.stored.fontSize, 12);
    CHECK_EQ(m.font_size_text(), std::string("12"));
    m.set_font("", "300");
    CHECK(m.pending().fontFace.empty() && m.pending().fontSize == 0);
    b.face.clear();
    CHECK_EQ(m.default_font_face(), std::string(prefs_text::kSystemFont));
}

TEST("prefs: the template list starts with Automatic and keeps a folder from elsewhere") {
    FakePrefs b;
    b.installed = { "/p/webview-ui/gatefold", "/p/webview-ui/simple" };
    PrefsModel m(b);
    m.load();
    const auto labels = m.template_labels();
    CHECK_EQ(labels.size(), (size_t)3);
    CHECK_EQ(labels.back(), std::string("simple"));
    CHECK_EQ(m.template_index(), 0);
    m.set_template_index(2);
    CHECK_EQ(m.pending().webTemplate, std::string("/p/webview-ui/simple"));
    CHECK_EQ(m.template_index(), 2);
    b.stored.webTemplate = "/elsewhere/mine/";
    m.load();
    CHECK_EQ(m.template_index(), 3);
    const auto custom = m.template_labels();
    CHECK_EQ(custom.back(), std::string("/elsewhere/mine/"));
    m.set_template_index(0);
    CHECK(m.pending().webTemplate.empty());
    FakePrefs none;
    PrefsModel e(none);
    e.load();
    const auto nothing = e.template_labels();
    CHECK_EQ(nothing.front(), std::string(prefs_text::kNoTemplates));
}

TEST("prefs: the preview is the template's own image, else the one captured for it") {
    const fs::path dir = fresh_dir("jsp_prefs_preview");
    const fs::path a = dir / "a", c = dir / "my theme";
    fs::create_directories(a);
    fs::create_directories(c);
    FakePrefs none;
    PrefsModel e(none);
    e.load();
    CHECK(e.preview_image().empty());
    FakePrefs b;
    b.installed = { str(a), str(c) };
    PrefsModel m(b);
    m.load();
    CHECK_EQ(m.preview_image(), "cache/" + PrefsModel::preview_cache_name(str(a)));
    write_file(str(a / "screenshot.jpg"), "x");
    CHECK_EQ(m.preview_image(), str(a / "screenshot.jpg"));
    write_file(str(a / "preview.png"), "x");
    CHECK_EQ(m.preview_image(), str(a / "preview.png"));
    m.set_template_index(2);
    CHECK_EQ(m.preview_image(), "cache/" + PrefsModel::preview_cache_name(str(c)));
    CHECK_EQ(PrefsModel::preview_cache_name(str(c)).rfind("my_theme-", 0), (size_t)0);
    CHECK_EQ(PrefsModel::preview_cache_name(str(c) + "/"), PrefsModel::preview_cache_name(str(c)));
    CHECK(PrefsModel::preview_cache_name(str(dir / "x" / "a")) != PrefsModel::preview_cache_name(str(a)));
    fs::remove_all(dir);
}

TEST("prefs: code files are the template's, then each panel's, without duplicates") {
    const fs::path profile = fresh_dir("jsp_prefs_code");
    const fs::path tpl = profile / "webview-ui" / "demo";
    fs::create_directories(tpl);
    write_file(str(tpl / "index.html"), "<p>hi</p>\n");
    write_file(str(tpl / "app.js"), "let a = 1;\n");
    write_file(str(profile / "panel.js"), "var x;\n");
    FakePrefs b;
    b.profileDir = str(profile);
    b.root = str(tpl);
    b.panels = { { "Now playing", { str(profile / "panel.js"), str(tpl / "app.js") } } };
    PrefsModel m(b);
    m.load();
    const auto labels = m.file_labels();
    CHECK_EQ(labels.size(), (size_t)3);
    if (labels.size() == 3) {
        CHECK_EQ(labels[0], std::string("Web UI: demo/index.html"));
        CHECK_EQ(labels[1], std::string("Web UI: demo/app.js"));
        CHECK_EQ(labels[2], std::string("Now playing: panel.js"));
    }
    CHECK_EQ(m.file_index(), 0);
    CHECK_EQ(m.code_status(), std::string("webview-ui/demo/index.html"));
    FakePrefs empty;
    PrefsModel e(empty);
    e.load();
    CHECK_EQ(e.file_index(), -1);
    CHECK(e.code().empty());
    CHECK_EQ(e.code_status(), std::string(prefs_text::kNoFiles));
    fs::remove_all(profile);
}

TEST("prefs: saving keeps the file's line endings and BOM, a syntax error isn't written") {
    const fs::path profile = fresh_dir("jsp_prefs_save");
    write_file(str(profile / "a.js"), "\xEF\xBB\xBFlet a = 1;\r\nlet b = 2;\r\n");
    write_file(str(profile / "b.css"), "p { }\n");
    FakePrefs b;
    b.profileDir = str(profile);
    b.panels = { { "P", { str(profile / "a.js"), str(profile / "b.css") } } };
    PrefsModel m(b);
    m.load();
    CHECK_EQ(m.code(), std::string("let a = 1;\nlet b = 2;\n"));
    m.set_code("let a = 3;\r\nlet b = 2;\n");
    CHECK(m.code_dirty());
    CHECK(m.changed());
    CHECK(m.save_code().empty());
    CHECK_EQ(read_file(str(profile / "a.js")), std::string("\xEF\xBB\xBFlet a = 3;\r\nlet b = 2;\r\n"));
    CHECK_EQ(m.code_status(), std::string("Saved a.js"));
    CHECK(!m.changed());

    m.set_code("let = ;");
    const std::string err = m.save_code();
    CHECK(err.rfind("Not saved: ", 0) == 0);
    CHECK_EQ(m.code_status(), err);
    CHECK_EQ(read_file(str(profile / "a.js")), std::string("\xEF\xBB\xBFlet a = 3;\r\nlet b = 2;\r\n"));
    m.revert_code();
    CHECK(!m.code_dirty());

    m.select_file(1);
    m.set_code("p { color: red }\n");
    m.select_file(0);
    CHECK(m.changed());
    CHECK(m.apply().empty());
    CHECK_EQ(read_file(str(profile / "b.css")), std::string("p { color: red }\n"));
    CHECK_EQ(b.written.size(), (size_t)2);
    m.select_file(1);
    m.set_code("p { }\n");
    m.set_verbose(true);
    m.discard_code();
    CHECK(m.pending().verbose);
    CHECK(!m.code_dirty());
    m.set_code("p { }\n");
    m.reset();
    CHECK(!m.changed());
    fs::remove_all(profile);
}

TEST("prefs: the MCP token is masked until shown, each client's command carries it") {
    FakePrefs b;
    PrefsModel m(b);
    m.load();
    CHECK_EQ(m.mcp_token(false), std::string("************"));
    CHECK_EQ(m.mcp_token(true), std::string("0123456789abcdef"));
    const auto clients = m.mcp_client_labels();
    CHECK(clients.size() >= 6);
    CHECK_EQ(clients.front(), std::string("Claude Code"));
    CHECK_EQ(m.mcp_command(true),
             std::string("claude mcp add --transport http foo_js_panel http://127.0.0.1:41750/mcp --header \"Authorization: Bearer 0123456789abcdef\""));
    CHECK(m.mcp_command(false).find("0123456789abcdef") == std::string::npos);
    m.set_mcp_client(1);
    CHECK(m.mcp_command(true).rfind("[mcp_servers.foo_js_panel]", 0) == 0);
    m.set_mcp_client(99);
    CHECK_EQ(m.mcp_client(), 1);
    m.mcp_new_token();
    CHECK_EQ(b.newTokens, 1);
    CHECK(m.mcp_command(true).find("fedcba9876543210") != std::string::npos);
    m.set_mcp_enabled(true);
    CHECK(m.changed());
    m.apply();
    CHECK(b.stored.mcpEnabled);
}

TEST("prefs: the credit's version line") {
    CHECK_EQ(prefs_text::version_line("1.2.3"), std::string("Version: 1.2.3"));
}
