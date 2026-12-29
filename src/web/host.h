#pragma once
#include "fb2k.h"
#include "core/js_engine.h"
#include "web/bridge.h"
#include "web/page_server.h"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace jsp::web {

constexpr GUID kWebPanelGuid = { 0x5F02B136, 0x54F4, 0x49D7, { 0xBC, 0x63, 0x78, 0x80, 0xAD, 0xEB, 0x26, 0x8D } };
constexpr const char* kWebPanelName = "Web Panel";

using Fields = std::optional<std::set<std::string>>;

std::string native_path(const char* fb2kPath);
std::string local_path(const std::string& path);
std::string fb2k_path(const std::string& path, t_uint32* subsong = nullptr);
std::string handle_id(const metadb_handle_ptr& h);
metadb_handle_ptr handle_from(const std::string& pathOrHandle);
std::string handle_ref(const Json& item);
metadb_handle_list handles_from(const Json& items);
Json track_json(const metadb_handle_ptr& h, const Fields& fields = std::nullopt);
Json tracks_json(metadb_handle_list_cref items, const Fields& fields = std::nullopt);
Fields fields_param(const Call& c);
bool wants(const Fields& fields, const char* key);
void add_locations(const Json& paths, std::function<void(metadb_handle_list_cref)> done);

struct PlaylistRef {
    t_size index;
    std::string guid;
};
PlaylistRef resolve_playlist(const Call& c, bool activeWhenOmitted = true);
std::string playlist_guid(t_size index);
t_size find_playlist(const std::string& guid);
std::string content_version(t_size playlist);
void bump_content_version(t_size playlist);
void check_version(const Call& c, t_size playlist);
void check_unlocked(t_size playlist, t_uint32 op);

std::string meta_first(const file_info& info, const char* name);
std::vector<std::string> meta_all(const file_info& info, const char* name);
std::string joined(const std::vector<std::string>& values, const char* sep = ", ");
Json strings(const std::vector<std::string>& values);
titleformat_object::ptr compile_tf(const std::string& pattern);
std::string eval_tf(const metadb_handle_ptr& h, const titleformat_object::ptr& tf);
std::string guid_string(const GUID& g);
bool parse_guid(const std::string& s, GUID& out);
double now_ms();
std::string dir_of(const std::string& path);
std::string file_name(const std::string& path);
std::string join_path(const std::string& dir, const std::string& name);

std::string profile_dir();
std::string templates_dir();
std::string template_root();
std::string chosen_template();
std::string template_preview_path(const std::string& dir);
std::vector<std::string> installed_templates();
std::vector<std::string> reload_windows_for(const std::string& path);
void set_template(const std::string& dir);
void choose_template(std::function<void()> done = {});
void import_template(std::function<void()> done = {});
std::string scale_image(const std::string& bytes, int maxSize, std::string& mime);
bool template_wants_gf();
Json gf_info(const std::string& window);
std::string data_dir();
bool origin_migrated();
void mark_origin_migrated(std::size_t values, const std::string& origin);
Json gf_track(const metadb_handle_ptr& h, bool wide = false);
metadb_handle_ptr gf_handle(const Json& ref);
metadb_handle_list gf_handles(const Json& refs);
std::string gf_art_url(const metadb_handle_ptr& h, const std::string& type = "front");

void serve(const std::string& url, const std::string& ifNoneMatch, std::function<void(Response)> done);
void note_page_wait(double ms);
void page_loaded(const std::string& window);
void put_pcm(const std::string& id, std::string bytes);
std::string take_pcm(const std::string& id);

void start();
void stop();
void log_page(const std::string& window, const std::string& level, const std::string& text);
void evaluate(WebWindow* w, const std::string& code, bool expression, std::function<void(Json)> done);
void emit_window_state(WebWindow* w);

struct FileDialog {
    enum class Kind { Open, Folder, Save } kind = Kind::Open;
    std::string title, defaultPath, defaultName;
    bool multiple = false;
    std::vector<std::string> extensions;
};

WebWindow* open_popup(const Call& c, const std::string& id);
void file_dialog(WebWindow* parent, const FileDialog& spec, std::function<void(std::vector<std::string>)> done);
bool reveal_path(const std::string& path);
bool open_url(const std::string& url);
Json spawn_process(const std::string& executable, const std::vector<std::string>& args, const std::string& cwd, long long waitMs);
int popup_menu(WebWindow* window, const Menu& menu);
std::string platform_name();
struct PowerState {
    bool onBattery = false, saver = false;
    int percent = -1;
};
PowerState power_state();
double playback_rate();

struct TrayItem {
    std::string id, label, action;
    bool separator = false, title = false, checked = false, enabled = true;
};
struct TrayState {
    bool shown = false, player = false, hideOnMinimize = false, hideOnClose = false;
    std::string icon, tooltip;
    std::vector<TrayItem> items;
};
const TrayState& tray_state();
void tray_clicked(bool twice);
void tray_chosen(const std::string& id);
void tray_update();
void tray_stop();
void menus_stop();
void show_main_window();
void hide_main_window();

struct TaskbarButton {
    std::string id, icon, tooltip;
    bool enabled = true, visible = true;
};
bool taskbar_buttons(const std::vector<TaskbarButton>& buttons);
bool taskbar_progress(const std::string& state, double value);
void taskbar_clicked(const std::string& id);
std::string bridge_transport();

}

#define JSP_WEB_API(name)                                         \
    static void name();                                           \
    static const ::jsp::web::Registrar name##_registrar(&name);   \
    static void name()
