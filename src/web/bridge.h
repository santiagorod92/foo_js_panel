#pragma once
#include "core/diagnostics.h"
#include "mcp/json.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace jsp::web {

using Json = pui::mcp::Json;

template <class T>
Json num(T n) {
    if constexpr (std::is_floating_point_v<T>) return n == n ? Json((double)n) : Json(0);
    else return Json((long long)n);
}

struct Error {
    std::string code, message;
};
[[noreturn]] void fail(std::string code, std::string message);

class Call {
public:
    Call(std::string window, Json params);
    const std::string& window() const { return m_window; }
    const Json& params() const { return m_params; }
    const Json& operator[](std::string_view key) const { return m_params[key]; }
    bool has(std::string_view key) const;
    std::string str(std::string_view key, const std::string& fallback = {}) const;
    double number(std::string_view key, double fallback = 0) const;
    long long integer(std::string_view key, long long fallback = 0) const;
    bool flag(std::string_view key, bool fallback = false) const;
    const Json& array(std::string_view key) const;
    const Json& object(std::string_view key) const;
    std::string required(std::string_view key) const;

private:
    std::string m_window;
    Json m_params;
};

using Reply = std::function<void(Json)>;
using SyncHandler = std::function<Json(const Call&)>;
using AsyncHandler = std::function<void(const Call&, Reply)>;
using Task = std::function<void()>;
using Post = std::function<void(Task)>;

void def(const char* method, SyncHandler handler);
void def_async(const char* method, AsyncHandler handler);
bool has_method(const std::string& method);
std::vector<std::string> method_names();
void dispatch(const std::string& method, const Json& params, const std::string& window, Reply done);
std::vector<CallTiming> call_timings();
Json error_envelope(const std::string& code, const std::string& message);
Json error_envelope(const Error& e);

struct Registrar {
    explicit Registrar(void (*fn)());
};
void register_all();

void set_post(Post post);
void post(Task task);
void background(std::function<Json()> work, Reply reply);
void set_trace(std::function<void(const std::string&)> trace);
void trace(const std::string& line);

struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
};

struct WindowState {
    bool maximized = false, minimized = false, fullscreen = false, topmost = false, focused = false;
    Rect bounds;
};

class WebWindow {
public:
    virtual ~WebWindow() = default;
    virtual void run_script(const std::string& js) = 0;
    virtual WindowState state() = 0;
    virtual void set_bounds(const Rect& px) = 0;
    virtual Rect set_min_size(double w, double h) = 0;
    virtual void set_frameless(bool on) = 0;
    virtual void minimize() = 0;
    virtual void maximize() = 0;
    virtual void restore() = 0;
    virtual void close() = 0;
    virtual void focus() = 0;
    virtual void set_title(const std::string& title) = 0;
    virtual std::string title() = 0;
    virtual void start_drag() = 0;
    virtual void set_fullscreen(bool on) = 0;
    virtual void set_always_on_top(bool on) = 0;
    virtual void set_drag_regions(std::vector<Rect> regions, bool exclude) = 0;
    virtual void reload() = 0;
    virtual Json drop() = 0;
    virtual double zoom() { return 1; }
    virtual double set_zoom(double z) { return z; }
    virtual double scale() { return 1; }
    virtual bool supports_css_drag() { return false; }
    virtual void set_background(const std::string&) {}
    virtual void titlebar_double_click() {}
    virtual void set_chrome_band(double) {}
    virtual void capture(std::function<void(std::string png)> done) { done({}); }
    virtual bool set_backdrop(const std::string&, bool) { return false; }

    std::string id, url, profile = "legacy";
    bool main = false, panel = false, frameless = false;
};

void attach(WebWindow* w);
void detach(WebWindow* w);
WebWindow* find_window(const std::string& id);
std::vector<WebWindow*> windows();
bool active();
void subscribe(WebWindow* w, const std::string& event, bool on);
bool subscribed(const std::string& event);
void emit(const std::string& event, const Json& payload);
void emit_to(const std::string& window, const std::string& event, const Json& payload);
std::string emit_script(const std::string& event, const Json& payload);

std::string bridge_script(std::string_view platform, std::string_view transport, const Json& gfInfo = Json());
std::string eval_script(long long id, const std::string& code, bool expression);

struct ConsoleLine {
    unsigned long long seq = 0;
    std::string window, level, text;
};
void console_push(const std::string& window, const std::string& level, const std::string& text);
std::vector<ConsoleLine> console_since(unsigned long long& seen);
std::string mime_for(std::string_view path);
bool resolve_page(const std::string& root, std::string_view urlPath, std::string& out);
std::string percent_decode(std::string_view s);
std::string percent_encode(std::string_view s);
std::string url_path(std::string_view url);
inline constexpr const char* kMigratePage = "/__jsp_migrate.html";
std::string migrate_page(const std::string& sendJs);
std::string restore_script(const Json& items, const std::string& origin);
std::map<std::string, std::string> url_query(std::string_view url);
std::string base64_decode(std::string_view s);
std::string sniff_image_mime(std::string_view bytes);
bool looks_synced(std::string_view lyrics);
double volume_percent(float db);
float volume_db(double percent);
std::string playback_order_name(std::string_view fb2kName, std::size_t index);
std::vector<float> resample(const std::vector<float>& in, unsigned from, unsigned to);
Json waveform_points(const std::vector<float>& values, bool isSigned, bool db, double& maxAmplitude);
std::string lower(std::string_view s);
bool icontains(std::string_view hay, std::string_view needle);
std::string expand_path_vars(std::string path, const std::map<std::string, std::string>& vars);
std::uint64_t fnv1a(std::string_view bytes);
bool ico_pick(std::string_view ico, int size, std::size_t& offset, std::size_t& length);
unsigned shortcut_code(unsigned vk, bool ctrl, bool alt, bool shift, bool win);

}
