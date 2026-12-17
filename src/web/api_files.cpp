#include "web/host.h"
#include "core/fs_util.h"
#include "core/log.h"
#include "core/packages.h"
#include "core/platform.h"
#include "mcp/mcp.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <cstdlib>

namespace jsp::web {

namespace fs = std::filesystem;

namespace {

std::string path_param(const Call& c, const char* key = "path") {
    const std::string p = local_path(c.required(key));
#ifdef _WIN32
    const bool absolute = (p.size() > 2 && p[1] == ':') || p.rfind("\\\\", 0) == 0;
#else
    const bool absolute = !p.empty() && p[0] == '/';
#endif
    if (!absolute) fail("INVALID_PATH", std::string(key) + " is not an absolute path");
    return p;
}

struct Stat {
    bool exists = false, dir = false;
};

Stat stat_of(const std::string& p) {
    std::error_code ec;
    const auto s = fs::status(fs_path(p), ec);
    return { !ec && fs::exists(s), !ec && fs::is_directory(s) };
}

bool append_file(const std::string& p, const std::string& data) {
#ifdef _WIN32
    FILE* f = _wfopen(fs_path(p).c_str(), L"ab");
#else
    FILE* f = std::fopen(p.c_str(), "ab");
#endif
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

bool write_atomic(const std::string& p, const std::string& data) {
    const std::string tmp = p + ".tmp-web";
    if (!write_file(tmp, data)) return false;
    std::error_code ec;
    fs::rename(fs_path(tmp), fs_path(p), ec);
    if (ec) fs::remove(fs_path(tmp), ec);
    return !ec;
}

bool matches(const std::string& name, const std::string& ext) {
    if (ext.empty()) return true;
    const std::size_t dot = name.rfind('.');
    return dot != std::string::npos && lower(name.substr(dot + 1)) == ext;
}

FileDialog dialog_spec(const Call& c, FileDialog::Kind kind, const char* title) {
    FileDialog d;
    d.kind = kind;
    d.title = c.str("title", title);
    d.defaultPath = c.has("defaultPath") ? local_path(c.str("defaultPath")) : std::string();
    d.defaultName = c.str("defaultName");
    d.multiple = c.flag("multiple");
    for (const Json& f : c.array("filters").items())
        for (const Json& e : f["extensions"].items())
            if (e.is_string()) d.extensions.push_back(e.as_string());
    return d;
}

}

JSP_WEB_API(register_files) {
    def_async("titleformat.eval", [](const Call& c, Reply reply) {
        const std::string pattern = c.required("pattern");
        const std::string path = c.str("path");
        const auto tf = compile_tf(pattern);
        if (path.empty()) {
            pfc::string8 out;
            const bool now = playback_control::get()->playback_format_title(nullptr, out, tf, nullptr, playback_control::display_level_all);
            if (!now) {
                metadb_handle_ptr h;
                if (playback_control::get()->get_now_playing(h)) h->format_title(nullptr, out, tf, nullptr);
            }
            return reply(Json::object().set("path", "").set("pattern", pattern).set("result", out.c_str()).set("infoAvailable", now));
        }
        const metadb_handle_ptr h = handle_from(path);
        background(
            [=] {
                metadb_info_container::ptr ic;
                const bool info = h.is_valid() && h->get_info_ref(ic);
                return Json::object().set("path", path).set("pattern", pattern).set("result", eval_tf(h, tf)).set("infoAvailable", info);
            },
            reply);
    });
    def_async("titleformat.evalFieldsBatch", [](const Call& c, Reply reply) {
        const Json paths = c.array("paths");
        const Json fields = c.object("fields");
        if (fields.keys().empty()) return reply(Json::object().set("total", 0).set("successCount", 0).set("errorCount", 0).set("results", Json::array()));
        std::vector<std::pair<std::string, titleformat_object::ptr>> compiled;
        for (const auto& k : fields.keys())
            if (fields[k].is_string()) compiled.push_back({ k, compile_tf(fields[k].as_string()) });
        background(
            [paths, compiled] {
                Json rows = Json::array();
                size_t good = 0, bad = 0;
                for (const Json& p : paths.items()) {
                    const std::string path = p.is_string() ? p.as_string() : std::string();
                    const metadb_handle_ptr h = path.empty() ? metadb_handle_ptr() : handle_from(path);
                    if (!h.is_valid()) {
                        rows.push(Json::object().set("path", path).set("success", false).set("error", "invalid path"));
                        bad++;
                        continue;
                    }
                    metadb_info_container::ptr ic;
                    Json row = Json::object().set("path", path).set("success", true).set("infoAvailable", h->get_info_ref(ic));
                    for (const auto& [k, tf] : compiled) row.set(k, eval_tf(h, tf));
                    rows.push(row);
                    good++;
                }
                return Json::object().set("total", num(paths.items().size())).set("successCount", num(good)).set("errorCount", num(bad)).set("results", rows);
            },
            reply);
    });

    def_async("file.read", [](const Call& c, Reply reply) {
        const std::string p = path_param(c);
        const bool binary = c.str("encoding") == "binary";
        background(
            [p, binary] {
                const Stat s = stat_of(p);
                if (s.dir) fail("INVALID_PATH", "not a regular file");
                if (!s.exists) fail("NOT_FOUND", "no such file");
                const std::string d = read_file(p);
                if (binary) return Json::object().set("content", pui::mcp::base64(d)).set("size", num(d.size())).set("encoding", "base64");
                return Json::object().set("content", d).set("size", num(d.size()));
            },
            reply);
    });
    def_async("file.write", [](const Call& c, Reply reply) {
        const std::string p = path_param(c);
        const bool binary = c.str("encoding") == "binary";
        const std::string content = c.str("content");
        const std::string data = binary && content.rfind("base64:", 0) == 0 ? base64_decode(content) : content;
        const bool append = c.flag("append"), atomic = c.flag("atomic");
        background(
            [=] {
                std::error_code ec;
                fs::create_directories(fs_path(dir_of(p)), ec);
                const bool ok = append ? append_file(p, data) : atomic ? write_atomic(p, data) : write_file(p, data);
                if (!ok) fail("OPERATION_FAILED", "the file cannot be written");
                return Json::object().set("bytesWritten", (long long)fs::file_size(fs_path(p), ec));
            },
            reply);
    });
    def("file.exists", [](const Call& c) {
        const Stat s = stat_of(path_param(c));
        return Json::object().set("exists", s.exists).set("isFile", s.exists && !s.dir).set("isDirectory", s.dir);
    });
    def_async("file.list", [](const Call& c, Reply reply) {
        const std::string p = path_param(c);
        const std::string pattern = c.str("pattern", "*");
        const bool recursive = c.flag("recursive");
        background(
            [=] {
                const Stat s = stat_of(p);
                if (!s.dir) fail(s.exists ? "INVALID_PATH" : "NOT_FOUND", s.exists ? "not a directory" : "no such directory");
                const std::string ext = pattern.rfind("*.", 0) == 0 && pattern != "*.*" ? lower(pattern.substr(2)) : std::string();
                Json files = Json::array(), dirs = Json::array(), items = Json::array();
                std::vector<std::string> fileList, dirList;
                std::error_code ec;
                auto visit = [&](const fs::directory_entry& e) {
                    const std::string full = fs_utf8(e.path());
                    const std::string out = recursive ? full : fs_utf8(e.path().filename());
                    std::error_code e2;
                    if (e.is_directory(e2)) dirList.push_back(out);
                    else if (matches(fs_utf8(e.path().filename()), ext)) fileList.push_back(out);
                };
                if (recursive)
                    for (auto it = fs::recursive_directory_iterator(fs_path(p), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) visit(*it);
                else
                    for (auto it = fs::directory_iterator(fs_path(p), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) visit(*it);
                for (const auto& d : dirList) {
                    dirs.push(d);
                    items.push(d);
                }
                for (const auto& f : fileList) {
                    files.push(f);
                    items.push(f);
                }
                return Json::object().set("files", files).set("directories", dirs).set("items", items);
            },
            reply);
    });
    def_async("file.delete", [](const Call& c, Reply reply) {
        const std::string p = path_param(c);
        const bool trash = c.flag("moveToTrash", true);
        background(
            [p, trash] {
                const Stat s = stat_of(p);
                if (!s.exists) fail("NOT_FOUND", "no such file");
                std::error_code ec;
                bool done;
                if (trash) done = ui::move_to_trash(p);
                else if (s.dir && !fs::is_empty(fs_path(p), ec)) fail("OPERATION_FAILED", "the directory is not empty");
                else done = fs::remove(fs_path(p), ec);
                if (!done) fail("OPERATION_FAILED", "the file cannot be deleted");
                return Json();
            },
            reply);
    });
    def("file.mkdir", [](const Call& c) {
        const std::string p = path_param(c);
        const Stat s = stat_of(p);
        if (s.exists && !s.dir) fail("INVALID_PATH", "a file is at that path");
        if (s.exists) return Json::object().set("created", false).set("message", "Directory already exists");
        std::error_code ec;
        if (!fs::create_directories(fs_path(p), ec)) fail("OPERATION_FAILED", ec.message());
        return Json::object().set("created", true);
    });
    def_async("file.copy", [](const Call& c, Reply reply) {
        const std::string src = path_param(c, "source"), dst = path_param(c, "destination");
        const bool overwrite = c.flag("overwrite");
        const std::string rs = c.str("source"), rd = c.str("destination");
        background(
            [=] {
                const Stat s = stat_of(src);
                if (!s.exists) fail("NOT_FOUND", "no such source");
                std::error_code ec;
                auto opts = fs::copy_options::recursive | (overwrite ? fs::copy_options::overwrite_existing : fs::copy_options::skip_existing);
                if (s.dir) fs::create_directories(fs_path(dst), ec);
                fs::copy(fs_path(src), fs_path(dst), opts, ec);
                if (ec) fail("OPERATION_FAILED", ec.message());
                return Json::object().set("source", rs).set("destination", rd);
            },
            reply);
    });
    def("file.getInfo", [](const Call& c) {
        const std::string p = path_param(c);
        const Stat s = stat_of(p);
        if (!s.exists) return Json::object().set("exists", false);
        std::error_code ec;
        const auto when = fs::last_write_time(fs_path(p), ec);
        const auto sys = std::chrono::time_point_cast<std::chrono::milliseconds>(when - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
        const std::string name = file_name(p);
        const std::size_t dot = name.rfind('.');
        return Json::object()
            .set("exists", true)
            .set("isDirectory", s.dir)
            .set("isFile", !s.dir)
            .set("size", s.dir ? 0LL : (long long)fs::file_size(fs_path(p), ec))
            .set("modified", (long long)sys.time_since_epoch().count())
            .set("name", name)
            .set("extension", dot == std::string::npos || dot == 0 ? std::string() : name.substr(dot))
            .set("parent", dir_of(p));
    });

    def("shell.showInExplorer", [](const Call& c) {
        const std::string p = path_param(c);
        if (!stat_of(p).exists) fail("NOT_FOUND", "no such file");
        if (!reveal_path(p)) fail("OPERATION_FAILED", "the file manager cannot be opened");
        return Json();
    });
    def("shell.openExternal", [](const Call& c) {
        const std::string url = c.required("url");
        const std::string scheme = lower(url.substr(0, url.find(':')));
        if (scheme != "http" && scheme != "https" && scheme != "mailto") fail("INVALID_PARAMS", "only http, https and mailto URLs");
        if (!open_url(url)) fail("OPERATION_FAILED", "the URL cannot be opened");
        return Json();
    });
    def("shell.spawn", [](const Call& c) {
        std::vector<std::string> args;
        for (const Json& a : c.array("args").items()) args.push_back(a.is_string() ? a.as_string() : a.dump());
        return spawn_process(c.required("executable"), args, c.has("cwd") ? local_path(c.str("cwd")) : std::string(), c.integer("waitForExitMs"));
    });

    def_async("dialog.openFile", [](const Call& c, Reply reply) {
        file_dialog(find_window(c.window()), dialog_spec(c, FileDialog::Kind::Open, "Open File"), [reply](std::vector<std::string> paths) {
            Json out = Json::array();
            for (const auto& p : paths) out.push(p);
            reply(Json::object().set("canceled", paths.empty()).set("filePaths", out));
        });
    });
    def_async("dialog.openFolder", [](const Call& c, Reply reply) {
        file_dialog(find_window(c.window()), dialog_spec(c, FileDialog::Kind::Folder, "Select Folder"), [reply](std::vector<std::string> paths) {
            reply(Json::object().set("canceled", paths.empty()).set("folderPath", paths.empty() ? std::string() : paths.front()));
        });
    });
    def_async("dialog.saveFile", [](const Call& c, Reply reply) {
        file_dialog(find_window(c.window()), dialog_spec(c, FileDialog::Kind::Save, "Save File"), [reply](std::vector<std::string> paths) {
            reply(Json::object().set("canceled", paths.empty()).set("filePath", paths.empty() ? std::string() : paths.front()));
        });
    });

    def("webview.getSource", [](const Call&) {
        const std::string root = template_root(), templates = templates_dir();
        const bool inProfile = !root.empty() && root.rfind(templates, 0) == 0;
        Json d = Json::object()
                     .set("source", inProfile ? "activeTemplate" : "componentDirectory")
                     .set("directory", root)
                     .set("activeTemplateName", file_name(root))
                     .set("templatesDirectory", templates);
        if (inProfile) d.set("templateName", file_name(root));
        return d;
    });
    def("webui.installTemplate", [](const Call&) {
        post([] { import_template(); });
        return Json();
    });
    def("misc.showConsole", [](const Call&) {
        if (!standard_commands::run_main(standard_commands::guid_main_show_console)) fail("NOT_SUPPORTED", "the console is not available");
        return Json();
    });
    def("misc.showPreferences", [](const Call&) {
        if (!standard_commands::run_main(standard_commands::guid_main_preferences)) fail("OPERATION_FAILED", "the preferences cannot be opened");
        return Json();
    });
}


namespace {

std::set<std::string>& picked() {
    static std::set<std::string> p;
    return p;
}

std::string storage_path(const Call& c, bool allowRoot = false) {
    const std::string rel = c.str("path");
    if (rel.empty() && allowRoot) return data_dir();
    std::string out;
    if (rel.empty() || !resolve_page(data_dir(), "/" + rel, out)) fail("INVALID_PATH", "not a path inside the theme's data folder");
#ifdef _WIN32
    std::replace(out.begin(), out.end(), '/', '\\');
#endif
    return out;
}

long long modified_ms(const std::string& p) {
    std::error_code ec;
    const auto when = fs::last_write_time(fs_path(p), ec);
    if (ec) return 0;
    return (long long)std::chrono::time_point_cast<std::chrono::milliseconds>(when - fs::file_time_type::clock::now() + std::chrono::system_clock::now()).time_since_epoch().count();
}

std::string encoded(const std::string& data, const std::string& encoding) { return encoding == "base64" ? pui::mcp::base64(data) : data; }
std::string decoded(const std::string& data, const std::string& encoding) { return encoding == "base64" ? base64_decode(data) : data; }

AsyncHandler gf_dialog(FileDialog::Kind kind, const char* title) {
    return [kind, title](const Call& c, Reply reply) {
        file_dialog(find_window(c.window()), dialog_spec(c, kind, title), [kind, reply](std::vector<std::string> paths) {
            for (const auto& p : paths) picked().insert(p);
            Json r = Json::object().set("canceled", paths.empty());
            if (kind == FileDialog::Kind::Open) {
                Json list = Json::array();
                for (const auto& p : paths) list.push(p);
                r.set("paths", list);
            } else {
                r.set("path", paths.empty() ? std::string() : paths.front());
            }
            reply(r);
        });
    };
}

}

JSP_WEB_API(register_gf_files) {
    def_async("gf/titleformat.evalBatch", [](const Call& c, Reply reply) {
        const metadb_handle_list l = gf_handles(c.array("tracks"));
        const Json fields = c.object("fields");
        std::vector<std::pair<std::string, titleformat_object::ptr>> compiled;
        for (const auto& k : fields.keys())
            if (fields[k].is_string()) compiled.push_back({ k, compile_tf(fields[k].as_string()) });
        background(
            [l, compiled] {
                Json rows = Json::array();
                for (t_size i = 0; i < l.get_count(); i++) {
                    Json row = Json::object();
                    for (const auto& [k, tf] : compiled) row.set(k, eval_tf(l[i], tf));
                    rows.push(row);
                }
                return Json::object().set("rows", rows);
            },
            reply);
    });
    def("gf/titleformat.evalNow", [](const Call& c) {
        pfc::string8 out;
        const auto tf = compile_tf(c.str("format"));
        if (!playback_control::get()->playback_format_title(nullptr, out, tf, nullptr, playback_control::display_level_all)) out.reset();
        return Json::object().set("value", out.c_str());
    });
    def_async("gf/dialog.openFile", gf_dialog(FileDialog::Kind::Open, "Open File"));
    def_async("gf/dialog.saveFile", gf_dialog(FileDialog::Kind::Save, "Save File"));
    def_async("gf/dialog.openFolder", gf_dialog(FileDialog::Kind::Folder, "Select Folder"));
    def("gf/picked.read", [](const Call& c) {
        const std::string p = c.required("path");
        if (!picked().count(p)) fail("PERMISSION_DENIED", "only files chosen in a dialog");
        const std::string data = read_file(local_path(p));
        return Json::object().set("content", encoded(data, c.str("encoding"))).set("size", num(data.size()));
    });
    def("gf/picked.write", [](const Call& c) {
        const std::string p = c.required("path");
        if (!picked().count(p)) fail("PERMISSION_DENIED", "only files chosen in a dialog");
        const std::string data = decoded(c.str("content"), c.str("encoding"));
        if (!write_file(local_path(p), data)) fail("IO", "the file cannot be written");
        return Json::object().set("size", num(data.size()));
    });
    def("gf/storage.read", [](const Call& c) {
        const std::string p = storage_path(c);
        std::error_code ec;
        if (!fs::is_regular_file(fs_path(p), ec)) fail("NOT_FOUND", "no such file");
        const std::string data = read_file(p);
        return Json::object().set("content", encoded(data, c.str("encoding"))).set("size", num(data.size()));
    });
    def("gf/storage.write", [](const Call& c) {
        const std::string p = storage_path(c);
        const std::string data = decoded(c.str("content"), c.str("encoding"));
        std::error_code ec;
        fs::create_directories(fs_path(dir_of(p)), ec);
        if (!write_atomic(p, data)) fail("IO", "the file cannot be written");
        return Json::object().set("size", num(data.size()));
    });
    def("gf/storage.stat", [](const Call& c) {
        const std::string p = storage_path(c, true);
        const Stat s = stat_of(p);
        std::error_code ec;
        Json r = Json::object().set("exists", s.exists).set("dir", s.dir);
        if (s.exists) r.set("size", s.dir ? 0LL : (long long)fs::file_size(fs_path(p), ec)).set("modified", modified_ms(p));
        return r;
    });
    def("gf/storage.remove", [](const Call& c) {
        const std::string p = storage_path(c);
        std::error_code ec;
        const auto removed = c.flag("recursive") ? fs::remove_all(fs_path(p), ec) : (fs::remove(fs_path(p), ec) ? 1 : 0);
        return Json::object().set("removed", (long long)removed);
    });
    def("gf/storage.list", [](const Call& c) {
        const std::string root = data_dir(), p = storage_path(c, true);
        Json entries = Json::array();
        std::error_code ec;
        const std::string prefix = c.str("path").empty() ? std::string() : c.str("path") + "/";
        for (auto it = fs::directory_iterator(fs_path(p), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            const bool dir = it->is_directory(e2);
            const std::string full = fs_utf8(it->path());
            entries.push(Json::object()
                             .set("path", prefix + fs_utf8(it->path().filename()))
                             .set("dir", dir)
                             .set("size", dir ? 0LL : (long long)it->file_size(e2))
                             .set("modified", modified_ms(full)));
        }
        return Json::object().set("entries", entries);
    });
    def("gf/shell.openUrl", [](const Call& c) {
        const std::string url = c.required("url");
        const std::string scheme = lower(url.substr(0, url.find(':')));
        if (scheme != "http" && scheme != "https" && scheme != "mailto") fail("INVALID_PARAMS", "only http, https and mailto URLs");
        if (!open_url(url)) fail("OPERATION_FAILED", "the URL cannot be opened");
        return Json();
    });
    def("gf/shell.showFile", [](const Call& c) {
        const std::string p = local_path(c.required("path"));
        if (!stat_of(p).exists) fail("NOT_FOUND", "no such file");
        reveal_path(p);
        return Json();
    });
}


namespace {

std::string active_name() { return file_name(template_root()); }
std::string active_parent() { return dir_of(template_root()); }

std::string template_version(const std::string& dir) {
    Json j;
    if (!Json::parse(read_file(join_path(dir, "gatefold.json")), j) || !j["version"].is_string()) return {};
    return j["version"].as_string();
}

void reload_later(const std::string& dir) {
    post([dir] { set_template(dir); });
}

}

JSP_WEB_API(register_gf_themes) {
    def("gf/theme.info", [](const Call&) {
        const std::string root = template_root();
        if (root.empty()) fail("NOT_FOUND", "no active template");
        const std::string old = join_path(active_parent(), "." + active_name() + ".old");
        Json r = Json::object().set("version", template_version(root));
        std::error_code ec;
        if (fs::is_regular_file(fs_path(join_path(old, "index.html")), ec)) r.set("previous", template_version(old));
        return r;
    });
    def("gf/theme.activate", [](const Call& c) {
        const std::string root = template_root();
        if (root.empty()) fail("NOT_FOUND", "no active template");
        std::string src;
        const std::string folder = c.required("folder");
        if (!resolve_page(data_dir(), "/" + folder, src)) fail("INVALID_PATH", "not a folder inside the theme's data folder");
        std::error_code ec;
        if (!fs::is_regular_file(fs_path(join_path(src, "index.html")), ec)) fail("INVALID_PARAMS", "the folder has no index.html");
        std::vector<std::pair<std::string, std::string>> files;
        for (auto it = fs::recursive_directory_iterator(fs_path(src), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            std::string rel = fs_utf8(fs::relative(it->path(), fs_path(src), e2));
            std::replace(rel.begin(), rel.end(), '\\', '/');
            files.emplace_back(rel, read_file(fs_utf8(it->path())));
        }
        for (const auto& k : c.object("sha256").keys()) {
            const bool found = std::any_of(files.begin(), files.end(), [&](const auto& f) { return f.first == k; });
            if (!found) fail("INVALID_PARAMS", "the folder lacks " + k);
        }
        std::string error;
        if (!install_folder(files, active_parent(), active_name(), error, true)) fail("IO", error);
        fs::remove_all(fs_path(src), ec);
        log::note("web", "template " + active_name() + " updated by the page to " + c.str("version") + " (" + std::to_string(files.size()) + " files)");
        reload_later(root);
        return Json::object().set("activated", true).set("version", c.str("version"));
    });
    def("gf/theme.rollback", [](const Call&) {
        const std::string root = template_root();
        if (root.empty()) fail("NOT_FOUND", "no active template");
        const fs::path current = fs_path(root), old = fs_path(join_path(active_parent(), "." + active_name() + ".old")),
                       swap = fs_path(join_path(active_parent(), "." + active_name() + ".swap"));
        std::error_code ec;
        if (!fs::is_regular_file(old / "index.html", ec)) fail("NOT_FOUND", "there is no previous version");
        fs::remove_all(swap, ec);
        fs::rename(current, swap, ec);
        if (ec) fail("IO", ec.message());
        fs::rename(old, current, ec);
        if (ec) {
            fs::rename(swap, current, ec);
            fail("IO", "the previous version cannot be put back");
        }
        fs::rename(swap, old, ec);
        log::note("web", "template " + active_name() + " rolled back by the page");
        reload_later(root);
        return Json::object().set("rolledBack", true);
    });
}

}
