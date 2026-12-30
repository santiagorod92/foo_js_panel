#include "prefs_model.h"
#include "fs_util.h"
#include "js_api_util.h"
#include "js_engine.h"
#include "mcp/mcp.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace jsp {

namespace {

constexpr std::size_t kMaxTemplateFiles = 1000;
constexpr int kMaxTemplateDepth = 8;

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string extension(const std::string& name) {
    const std::size_t dot = name.find_last_of('.');
    const std::size_t slash = name.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
    return lower(name.substr(dot + 1));
}

bool is_script(const std::string& path) {
    const std::string ext = extension(path);
    return ext == "js" || ext == "mjs";
}

std::string generic(const std::filesystem::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

std::string normal(const std::string& path) { return path.empty() ? path : fs_utf8(fs_path(path).lexically_normal()); }

std::string base_name(const std::string& path) {
    std::filesystem::path p = fs_path(path).lexically_normal();
    if (!p.has_filename()) p = p.parent_path();
    return fs_utf8(p.filename());
}

std::string lf_only(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
        if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) out += text[i];
    return out;
}

std::string with_crlf(const std::string& text) {
    std::string out;
    out.reserve(text.size() + text.size() / 16);
    for (char c : text) {
        if (c == '\n') out += '\r';
        out += c;
    }
    return out;
}

}

bool PrefsModel::is_text_file(const std::string& name) {
    static const char* const kExt[] = { "html", "htm", "js", "mjs", "cjs", "css", "json", "svg", "txt", "md", "xml", "ini" };
    const std::string ext = extension(name);
    return std::any_of(std::begin(kExt), std::end(kExt), [&](const char* e) { return ext == e; });
}

std::vector<std::string> PrefsModel::template_files(const std::string& root) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    if (root.empty()) return out;
    std::error_code ec;
    const fs::path base = fs_path(root);
    fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end && out.size() < kMaxTemplateFiles; it.increment(ec)) {
        const std::string name = fs_utf8(it->path().filename());
        const bool dir = it->is_directory(ec);
        if (name.empty() || name[0] == '.' || name == "node_modules" || (dir && it.depth() >= kMaxTemplateDepth)) {
            if (dir) it.disable_recursion_pending();
            continue;
        }
        if (dir || !it->is_regular_file(ec) || !is_text_file(name)) continue;
        out.push_back(generic(it->path().lexically_relative(base)));
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        const bool ai = lower(a) == "index.html", bi = lower(b) == "index.html";
        if (ai != bi) return ai;
        const bool ad = a.find('/') != std::string::npos, bd = b.find('/') != std::string::npos;
        if (ad != bd) return !ad;
        return lower(a) < lower(b);
    });
    return out;
}

void PrefsModel::load() {
    m_now = m_applied = m_b.load();
    m_templates = m_b.templates();
    m_docs.clear();
    m_file = -1;
    refresh_files();
}

bool PrefsModel::changed() const {
    if (!(m_now == m_applied)) return true;
    return std::any_of(m_docs.begin(), m_docs.end(), [](const auto& d) { return d.second.text != d.second.saved; });
}

std::string PrefsModel::apply() {
    if (!(m_now == m_applied)) {
        const bool templateChanged = normal(m_now.webTemplate) != normal(m_applied.webTemplate);
        m_b.store(m_now, m_applied);
        m_applied = m_now;
        if (templateChanged) refresh_files();
    }
    std::string first;
    const std::string current = m_file >= 0 ? m_files[(std::size_t)m_file].path : std::string();
    for (auto& [path, d] : m_docs)
        if (d.text != d.saved)
            if (std::string err = save(path, d); !err.empty() && first.empty()) first = err;
    if (first.empty() && !current.empty()) m_status = describe(current);
    else if (!first.empty()) m_status = first;
    return first;
}

void PrefsModel::reset() {
    const std::string keepTemplate = m_now.webTemplate;
    m_now = PrefsSettings{};
    m_now.webTemplate = keepTemplate;
    discard_code();
}

void PrefsModel::discard_code() {
    for (auto& [path, d] : m_docs) d.text = d.saved;
    if (m_file >= 0) m_status = describe(m_files[(std::size_t)m_file].path);
}

std::vector<std::string> PrefsModel::template_labels() const {
    std::vector<std::string> out{ m_templates.empty() ? prefs_text::kNoTemplates : prefs_text::kAutomatic };
    for (const std::string& t : m_templates) out.push_back(base_name(t));
    if (!m_now.webTemplate.empty() && template_index() == (int)m_templates.size() + 1) out.push_back(m_now.webTemplate);
    return out;
}

int PrefsModel::template_index() const {
    if (m_now.webTemplate.empty()) return 0;
    const std::string want = normal(m_now.webTemplate);
    for (std::size_t i = 0; i < m_templates.size(); ++i)
        if (normal(m_templates[i]) == want) return (int)i + 1;
    return (int)m_templates.size() + 1;
}

void PrefsModel::set_template_index(int i) {
    if (i <= 0) m_now.webTemplate.clear();
    else if ((std::size_t)i <= m_templates.size()) m_now.webTemplate = m_templates[(std::size_t)i - 1];
}

void PrefsModel::templates_changed() {
    m_templates = m_b.templates();
    m_now.webTemplate = m_applied.webTemplate = m_b.load().webTemplate;
    refresh_files();
}

std::string PrefsModel::template_folder() const { return m_b.template_root(); }

std::string PrefsModel::template_preview_file(const std::string& dir) {
    if (dir.empty()) return {};
    std::error_code ec;
    for (const char* name : { "preview.png", "preview.jpg", "screenshot.png", "screenshot.jpg" }) {
        const std::filesystem::path p = fs_path(dir) / name;
        if (std::filesystem::is_regular_file(p, ec)) return fs_utf8(p);
    }
    return {};
}

std::string PrefsModel::preview_cache_name(const std::string& dir) {
    std::filesystem::path p = fs_path(dir).lexically_normal();
    if (!p.has_filename()) p = p.parent_path();
    std::string name = fs_utf8(p.filename());
    for (char& c : name)
        if (!std::isalnum((unsigned char)c) && c != '-' && c != '_') c = '_';
    char hash[20];
    std::snprintf(hash, sizeof hash, "%016llx", fnv1a(fs_utf8(p)));
    return name + "-" + hash + ".png";
}

std::string PrefsModel::preview_image() const {
    const std::string dir = !m_now.webTemplate.empty() ? m_now.webTemplate : m_templates.empty() ? std::string() : m_templates.front();
    if (dir.empty()) return {};
    const std::string own = template_preview_file(dir);
    return own.empty() ? m_b.cached_preview(dir) : own;
}

std::string PrefsModel::describe(const std::string& path) const {
    const std::string profile = m_b.profile();
    if (is_under(path, profile)) return generic(fs_path(path).lexically_relative(fs_path(profile)));
    return path;
}

void PrefsModel::refresh_files() {
    const std::string was = m_file >= 0 ? m_files[(std::size_t)m_file].path : std::string();
    m_files.clear();
    const std::string root = m_b.template_root();
    if (!root.empty()) {
        const std::string name = base_name(root);
        for (const std::string& rel : template_files(root))
            m_files.push_back({ fs_utf8((fs_path(root) / fs_path(rel)).lexically_normal()), "Web UI: " + name + "/" + rel });
    }
    for (const auto& [panel, files] : m_b.panel_files())
        for (const std::string& f : files) {
            const std::string path = normal(f);
            if (std::any_of(m_files.begin(), m_files.end(), [&](const CodeFile& c) { return c.path == path || same_file(c.path, path); })) continue;
            m_files.push_back({ path, panel + ": " + describe(path) });
        }
    m_file = m_files.empty() ? -1 : 0;
    for (std::size_t i = 0; i < m_files.size(); ++i)
        if (m_files[i].path == was) m_file = (int)i;
    if (m_file >= 0) doc(m_files[(std::size_t)m_file].path);
    m_status = m_file >= 0 ? describe(m_files[(std::size_t)m_file].path) : std::string(prefs_text::kNoFiles);
}

std::vector<std::string> PrefsModel::file_labels() const {
    std::vector<std::string> out;
    for (const CodeFile& f : m_files) out.push_back(f.label);
    return out;
}

PrefsModel::Doc& PrefsModel::doc(const std::string& path) {
    Doc& d = m_docs[path];
    if (d.loaded) return d;
    std::string bytes;
    m_b.read(path, bytes);
    d.bom = bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF;
    std::string text = decode_text(std::move(bytes));
    d.crlf = text.find("\r\n") != std::string::npos;
    d.saved = d.text = lf_only(text);
    d.loaded = true;
    return d;
}

PrefsModel::Doc* PrefsModel::current() { return m_file >= 0 ? &doc(m_files[(std::size_t)m_file].path) : nullptr; }

const PrefsModel::Doc* PrefsModel::current() const {
    if (m_file < 0) return nullptr;
    const auto it = m_docs.find(m_files[(std::size_t)m_file].path);
    return it == m_docs.end() ? nullptr : &it->second;
}

void PrefsModel::select_file(int i) {
    if (i < 0 || (std::size_t)i >= m_files.size()) return;
    m_file = i;
    doc(m_files[(std::size_t)i].path);
    m_status = describe(m_files[(std::size_t)i].path);
}

const std::string& PrefsModel::code() const {
    static const std::string none;
    const Doc* d = current();
    return d ? d->text : none;
}

void PrefsModel::set_code(const std::string& text) {
    if (Doc* d = current()) d->text = lf_only(text);
}

bool PrefsModel::code_dirty() const {
    const Doc* d = current();
    return d && d->text != d->saved;
}

std::string PrefsModel::save(const std::string& path, Doc& d) {
    if (is_script(path))
        if (const std::string err = check_syntax(d.text, path); !err.empty()) return "Not saved: " + err;
    std::string bytes = d.crlf ? with_crlf(d.text) : d.text;
    if (d.bom) bytes.insert(0, "\xEF\xBB\xBF");
    if (!m_b.write(path, bytes)) return "Couldn't write " + path;
    d.saved = d.text;
    return {};
}

std::string PrefsModel::save_code() {
    if (m_file < 0) return {};
    const std::string& path = m_files[(std::size_t)m_file].path;
    const std::string err = save(path, doc(path));
    m_status = err.empty() ? "Saved " + describe(path) : err;
    return err;
}

void PrefsModel::revert_code() {
    if (Doc* d = current()) d->text = d->saved;
    if (m_file >= 0) m_status = describe(m_files[(std::size_t)m_file].path);
}

void PrefsModel::set_font(const std::string& face, const std::string& size) {
    const size_t a = face.find_first_not_of(" \t"), b = face.find_last_not_of(" \t");
    m_now.fontFace = a == std::string::npos ? std::string() : face.substr(a, b - a + 1);
    const int pt = atoi(size.c_str());
    m_now.fontSize = pt >= 4 && pt <= 72 ? pt : 0;
}

std::string PrefsModel::default_font_face() const {
    const std::string face = m_b.default_font_face();
    return face.empty() ? prefs_text::kSystemFont : face;
}

std::string PrefsModel::mcp_token(bool reveal) const {
    const std::string token = m_b.mcp_token();
    return reveal ? token : pui::mcp::mask_token(token, token);
}

std::vector<std::string> PrefsModel::mcp_client_labels() const {
    std::vector<std::string> out;
    for (const auto& c : pui::mcp::client_setups("foo_js_panel", m_b.mcp_url(), m_b.mcp_token())) out.push_back(c.name);
    return out;
}

void PrefsModel::set_mcp_client(int i) {
    if (i >= 0 && (std::size_t)i < mcp_client_labels().size()) m_client = i;
}

std::string PrefsModel::mcp_command(bool reveal) const {
    const std::string token = m_b.mcp_token();
    const auto clients = pui::mcp::client_setups("foo_js_panel", m_b.mcp_url(), token);
    if (m_client < 0 || (std::size_t)m_client >= clients.size()) return {};
    const std::string& text = clients[(std::size_t)m_client].text;
    return reveal ? text : pui::mcp::mask_token(text, token);
}

}
