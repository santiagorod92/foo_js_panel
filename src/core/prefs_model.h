#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace jsp {

struct PrefsSettings {
    bool hotReload = true;
    bool scaleDpi = false;
    bool navidromeLibrary = true;
    bool verbose = false;
    bool mcpEnabled = false;
    std::string webTemplate;
    std::string fontFace;
    int fontSize = 0;
    bool operator==(const PrefsSettings&) const = default;
};

struct CodeFile {
    std::string path;
    std::string label;
};

struct PrefsBackend {
    virtual ~PrefsBackend() = default;
    virtual PrefsSettings load() = 0;
    virtual void store(const PrefsSettings& now, const PrefsSettings& before) = 0;
    virtual std::vector<std::string> templates() = 0;
    virtual std::string template_root() = 0;
    virtual std::vector<std::pair<std::string, std::vector<std::string>>> panel_files() = 0;
    virtual std::string cached_preview(const std::string& templateDir) { (void)templateDir; return {}; }
    virtual std::string profile() = 0;
    virtual bool read(const std::string& path, std::string& bytes) = 0;
    virtual bool write(const std::string& path, const std::string& bytes) = 0;
    virtual std::string mcp_status() { return {}; }
    virtual std::string mcp_url() { return {}; }
    virtual std::string mcp_token() { return {}; }
    virtual void mcp_new_token() {}
    virtual std::string diagnostics() { return {}; }
    virtual std::string log_path() { return {}; }
    virtual std::string default_font_face() { return {}; }
    virtual int default_font_size() { return 9; }
};

namespace prefs_text {
inline constexpr const char* kTabs[] = { "General", "Web UI", "Code", "MCP", "Diagnostics" };
inline constexpr const char* kHotReload = "Reload scripts when their files change";
inline constexpr const char* kHotReloadNote = "A panel reloads when its script, or a file it includes or imports, is saved from any editor.";
inline constexpr const char* kScaleDpi = "Scale scripts with the display DPI";
inline constexpr const char* kScaleDpiNote = "window.DPI reports the display's DPI instead of 96, for scripts that size their fonts by it (JScript Panel 3).";
inline constexpr const char* kNavidrome = "Navidrome tracks in the library";
inline constexpr const char* kNavidromeNote = "Scripts see foo_navidrome's tracks in fb.GetLibraryItems() (applies on restart).";
inline constexpr const char* kFont = "Default font:";
inline constexpr const char* kFontSize = "Size:";
inline constexpr const char* kFontNote = "The font scripts get from window.GetFontDUI and GetFontCUI, and the one JS Panel draws its own text with, "
                                         "unless the panel or the Panels UI skin sets one. Leave it blank for foobar2000's default font.";
inline constexpr const char* kSystemFont = "System font";
inline constexpr const char* kTemplate = "Template:";
inline constexpr const char* kTemplateNote = "The folder the Web UI (JS Panel) user interface loads: a foo_ui_webview2 or Gatefold template with an index.html, "
                                             "installed in webview-ui in the profile folder. Choose \"Web UI (JS Panel)\" in Preferences › Display to use it.";
inline constexpr const char* kAutomatic = "Automatic (the first installed)";
inline constexpr const char* kNoTemplates = "(no template installed)";
inline constexpr const char* kBrowse = "Other folder...";
inline constexpr const char* kInstall = "Install from .zip...";
inline constexpr const char* kOpenFolder = "Open Folder";
inline constexpr const char* kNoPreview = "No preview yet: a template gets one the first time it is shown.";
inline constexpr const char* kFile = "File:";
inline constexpr const char* kNoFiles = "No files to edit: install a Web UI template or add a JS Panel to the layout.";
inline constexpr const char* kSave = "Save";
inline constexpr const char* kRevert = "Revert";
inline constexpr const char* kCodeNote = "Saving reloads the Web UI or the panels that use the file. The first time a file is saved, its original is kept in "
                                         "foo_js_panel/backups in the profile folder.";
inline constexpr const char* kMcpEnabled = "MCP server for AI assistants";
inline constexpr const char* kMcpNote = "Serves the Model Context Protocol on this computer (127.0.0.1) so AI assistants (Claude, Codex, Gemini, Cursor...) "
                                        "can read, write and fix panel scripts and Web UI templates. Every request needs the token.";
inline constexpr const char* kMcpStatus = "Status:";
inline constexpr const char* kMcpUrl = "URL:";
inline constexpr const char* kMcpToken = "Token:";
inline constexpr const char* kMcpShowToken = "Show the token";
inline constexpr const char* kMcpHideToken = "Hide the token";
inline constexpr const char* kMcpNewToken = "New token";
inline constexpr const char* kMcpClient = "Client:";
inline constexpr const char* kMcpCopy = "Copy command";
inline constexpr const char* kMcpCopied = "Copied to the clipboard, with the token.";
inline constexpr const char* kMcpOff = "The server is off: the command works once it's on.";
inline constexpr const char* kDiagNote = "Found a bug? Turn on verbose logging, make the problem happen again, then copy the diagnostics and paste them "
                                         "into a new GitHub issue. Paths have your user name replaced; nothing is sent anywhere by itself.";
inline constexpr const char* kVerbose = "Verbose logging (for bug reports)";
inline constexpr const char* kVerboseNote = "Without it, only warnings and errors go to the log file.";
inline constexpr const char* kCopyDiagnostics = "Copy Diagnostics";
inline constexpr const char* kCopied = "Copied to the clipboard. Paste it into the bug report.";
inline constexpr const char* kCopyFailed = "Couldn't copy the diagnostics to the clipboard.";
inline constexpr const char* kOpenLogFolder = "Open Log Folder";
inline constexpr const char* kShowLog = "Show Log in Finder";
inline constexpr const char* kReportIssue = "Report an Issue...";
inline constexpr const char* kCheckUpdates = "Check for updates...";
inline constexpr const char* kLogFile = "Log file:";
inline constexpr const char* kNoLog = "(not open yet)";
inline constexpr const char* kAuthor = "Author: Santiago Rodriguez";
inline std::string version_line(const std::string& version) { return "Version: " + version; }
inline constexpr const char* kSourceUrl = "https://github.com/santiagorod92/foo_js_panel";
}

class PrefsModel {
public:
    explicit PrefsModel(PrefsBackend& b) : m_b(b) {}

    void load();
    bool changed() const;
    std::string apply();
    void reset();
    const PrefsSettings& pending() const { return m_now; }

    void set_hot_reload(bool on) { m_now.hotReload = on; }
    void set_scale_dpi(bool on) { m_now.scaleDpi = on; }
    void set_navidrome_library(bool on) { m_now.navidromeLibrary = on; }
    void set_verbose(bool on) { m_now.verbose = on; }
    void set_mcp_enabled(bool on) { m_now.mcpEnabled = on; }
    void set_font(const std::string& face, const std::string& size);
    std::string font_size_text() const { return m_now.fontSize > 0 ? std::to_string(m_now.fontSize) : std::string(); }
    std::string default_font_face() const;
    std::string default_font_size() const { return std::to_string(m_b.default_font_size()); }

    std::string mcp_status() const { return m_b.mcp_status(); }
    std::string mcp_url() const { return m_b.mcp_url(); }
    std::string mcp_token(bool reveal) const;
    void mcp_new_token() { m_b.mcp_new_token(); }
    std::vector<std::string> mcp_client_labels() const;
    int mcp_client() const { return m_client; }
    void set_mcp_client(int i);
    std::string mcp_command(bool reveal) const;

    std::vector<std::string> template_labels() const;
    int template_index() const;
    void set_template_index(int i);
    void templates_changed();
    std::string template_folder() const;
    std::string preview_image() const;

    void refresh_files();
    const std::vector<CodeFile>& files() const { return m_files; }
    std::vector<std::string> file_labels() const;
    int file_index() const { return m_file; }
    void select_file(int i);
    const std::string& code() const;
    void set_code(const std::string& text);
    bool code_dirty() const;
    std::string save_code();
    void revert_code();
    void discard_code();
    const std::string& code_status() const { return m_status; }

    std::string diagnostics() const { return m_b.diagnostics(); }
    std::string log_path() const { return m_b.log_path(); }

    static std::vector<std::string> template_files(const std::string& root);
    static bool is_text_file(const std::string& name);
    static std::string template_preview_file(const std::string& dir);
    static std::string preview_cache_name(const std::string& dir);

private:
    struct Doc {
        std::string saved;
        std::string text;
        bool crlf = false;
        bool bom = false;
        bool loaded = false;
    };

    Doc* current();
    const Doc* current() const;
    Doc& doc(const std::string& path);
    std::string save(const std::string& path, Doc& d);
    std::string describe(const std::string& path) const;

    PrefsBackend& m_b;
    PrefsSettings m_now, m_applied;
    std::vector<std::string> m_templates;
    std::vector<CodeFile> m_files;
    int m_file = -1;
    std::map<std::string, Doc> m_docs;
    std::string m_status;
    int m_client = 0;
};

}
