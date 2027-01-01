#include "js_engine.h"
#include "js_api_util.h"
#include "fs_util.h"
#include "audio_meters.h"
#include "image_ops.h"
#include "image_cache.h"
#include "theme_patches.h"
#include "ui_module.h"
#include "quickjs.h"
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string_view>
#include <type_traits>
#include <utility>
#include <map>
#include <set>
#include <vector>

namespace jsp {

int JsHost::system_metric(int index) { return default_system_metric(index); }

using pui::gfx::Canvas;
using pui::gfx::Color;
using pui::gfx::FontSpec;
using pui::gfx::Rect;

namespace {

long long now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

long long now_us() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

JSValue JS_PRINTF_FORMAT_ATTR(2, 3) throw_api_error(JSContext* ctx, JS_PRINTF_FORMAT const char* fmt, ...) {
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    JS_ThrowInternalError(ctx, "%s", msg);
    JS_ResetUncatchableError(ctx);
    return JS_EXCEPTION;
}

JSClassID g_grClass = 0, g_fontClass = 0, g_tfClass = 0, g_handleClass = 0, g_listClass = 0, g_bitmapClass = 0, g_infoClass = 0,
          g_menuClass = 0, g_menuManagerClass = 0;
int g_nextWindowId = 1;
struct Graphics;
struct Bitmap {
    pui::gfx::ImagePtr image;
    std::shared_ptr<pui::gfx::Pixels> px;
    Graphics* open = nullptr;
    std::string path;
};
using BitmapPtr = std::shared_ptr<Bitmap>;
BitmapPtr* bitmap_of(JSValueConst v);

struct Graphics {
    Canvas* canvas = nullptr;
    int clips = 0;
    BitmapPtr target;
    std::unique_ptr<Canvas> own;
    ~Graphics();
};
void release_graphics(Graphics* g);
const pui::gfx::ImagePtr& drawable(JSContext* ctx, Bitmap& b);

constexpr std::size_t kSyntaxCheckMemory = 64u * 1024 * 1024;
constexpr Color kBackground(30, 30, 30);

}

std::string script_dir_of(const std::string& path) {
    const auto cut = path.find_last_of("/\\");
    return cut == std::string::npos ? std::string() : path.substr(0, cut + 1);
}

struct JsEngine::Impl {
    struct Timer {
        JSValue fn;
        bool repeat;
    };

    JsHost& host;
    int budgetMs;
    JSRuntime* rt = nullptr;
    JSContext* ctx = nullptr;
    std::string error;
    std::string dir;
    int w = 0, h = 0;
    int nextTimer = 1;
    std::vector<std::string> files;
    std::set<std::string> included;
    std::map<int, Timer> timers;
    long long deadline = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    struct Pending {
        JSValue resolve, reject;
        bool artists;
    };
    std::map<int, Pending> pending;
    int nextPending = 1;
    int windowId = g_nextWindowId++;
    JSValue props = JS_UNDEFINED;
    bool propsDirty = false;
    std::string scriptName, scriptAuthor, scriptVersion;
    std::string dialect;
    bool recordMissing = false;
    std::vector<std::string> missing, unreported;
    std::map<int, MenuCommand> menuCommands;
    int dlgCode = 0, minW = 0, minH = 0, maxW = 0, maxH = 0;

    Impl(JsHost& hst, int budget);
    ~Impl();

    void install_api();
    bool eval(const std::string& source, const std::string& filename);
    bool eval_module(const std::string& source, const std::string& filename);
    bool call(const char* name, int argc, JSValue* argv, bool* truthy = nullptr);
    void report_exception();
    void fail(const std::string& msg);
    void free_timers();
    int add_timer(JSValueConst fn, int ms, bool repeat);
    void clear_timer(int id);
    void drain_jobs();
    void report_missing();
    JSValue request_albums(bool artists);
    void settle(int id, const std::vector<LibraryAlbum>& albums, const std::string& error);
    void free_pending();
    void art_done(const TrackPtr& track, int artId, pui::gfx::ImagePtr image, const std::string& path);
    JSValueConst properties();
    void flush_properties();

    std::map<int, std::pair<JSValue, JSValue>> promises;
    std::map<int, JSValue> progressFns;
    int nextTask = 1;
    JSValue new_promise(int& id);
    void settle_promise(int id, JSValue value, bool ok = true);
    void image_loaded(int task, pui::gfx::ImagePtr image, const std::string& path);

    std::vector<std::string> includeDirs;
    struct Deferred {
        std::string name;
        std::vector<JSValue> args;
    };
    std::vector<Deferred> deferred;
    void run_deferred();
    void free_deferred();
    int running = 0, runningBase = 0;
    int modalDepth = 0;
    long long modalUs = 0;
    std::map<std::string, CallTiming> timings;
    struct Timed {
        Impl& e;
        const char* name;
        long long start, modalStart;
        Timed(Impl& impl, const char* n) : e(impl), name(n), start(now_us()), modalStart(impl.modalUs) {}
        ~Timed() {
            const double ms = (double)(now_us() - start - (e.modalUs - modalStart)) / 1000.0;
            CallTiming& t = e.timings[name];
            t.name = name;
            ++t.calls;
            t.totalMs += ms;
            t.maxMs = std::max(t.maxMs, ms);
        }
    };
    struct Budget {
        Impl& e;
        long long saved;
        explicit Budget(Impl& impl) : e(impl), saved(impl.deadline) {
            e.deadline = now_ms() + e.budgetMs;
            ++e.running;
        }
        ~Budget() {
            e.deadline = saved;
            --e.running;
        }
    };
    template <typename F>
    auto modal(F&& f) {
        ++modalDepth;
        const int base = runningBase;
        runningBase = running;
        const long long t0 = now_ms(), u0 = now_us();
        auto r = f();
        runningBase = base;
        --modalDepth;
        modalUs += now_us() - u0;
        if (deadline) deadline += now_ms() - t0;
        return r;
    }
};

namespace {

JsEngine::Impl* I(JSContext* ctx) { return static_cast<JsEngine::Impl*>(JS_GetContextOpaque(ctx)); }

std::string to_string(JSContext* ctx, JSValueConst v) {
    size_t len = 0;
    const char* s = JS_ToCStringLen2(ctx, &len, v, false);
    if (!s) return {};
    std::string out(s, len);
    JS_FreeCString(ctx, s);
    return out;
}

JSValue new_string(JSContext* ctx, const std::string& s) { return JS_NewStringLen(ctx, s.data(), s.size()); }

void set_str(JSContext* ctx, JSValueConst obj, const char* k, const std::string& v) { JS_SetPropertyStr(ctx, obj, k, new_string(ctx, v)); }

void set_int(JSContext* ctx, JSValueConst obj, const char* k, int v) { JS_SetPropertyStr(ctx, obj, k, JS_NewInt32(ctx, v)); }

std::string arg_str(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    return i < argc ? to_string(ctx, argv[i]) : std::string();
}

double arg_num(JSContext* ctx, int argc, JSValueConst* argv, int i, double def = 0) {
    double d = def;
    if (i < argc && JS_ToFloat64(ctx, &d, argv[i]) != 0) return def;
    return std::isfinite(d) ? d : def;
}

int arg_int(JSContext* ctx, int argc, JSValueConst* argv, int i, int def = 0) {
    return (int)std::lround(arg_num(ctx, argc, argv, i, def));
}

uint32_t arg_u32(JSContext* ctx, int argc, JSValueConst* argv, int i, uint32_t def = 0) {
    uint32_t v = def;
    if (i < argc && JS_ToUint32(ctx, &v, argv[i]) != 0) return def;
    return v;
}

bool arg_bool(JSContext* ctx, int argc, JSValueConst* argv, int i, bool def = false) {
    return i < argc && !JS_IsUndefined(argv[i]) ? JS_ToBool(ctx, argv[i]) > 0 : def;
}

std::vector<int> arg_ints(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    std::vector<int> out;
    int64_t n = 0;
    if (i >= argc || !JS_IsArray(argv[i]) || JS_GetLength(ctx, argv[i], &n) != 0) return out;
    for (int64_t k = 0; k < n; ++k) {
        JSValue v = JS_GetPropertyUint32(ctx, argv[i], (uint32_t)k);
        int32_t x = 0;
        if (JS_ToInt32(ctx, &x, v) == 0) out.push_back(x);
        JS_FreeValue(ctx, v);
    }
    return out;
}

std::vector<std::string> arg_strings(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    std::vector<std::string> out;
    int64_t n = 0;
    if (i >= argc || !JS_IsArray(argv[i]) || JS_GetLength(ctx, argv[i], &n) != 0) return out;
    for (int64_t k = 0; k < n; ++k) {
        JSValue v = JS_GetPropertyUint32(ctx, argv[i], (uint32_t)k);
        out.push_back(to_string(ctx, v));
        JS_FreeValue(ctx, v);
    }
    return out;
}

std::string fix_path(std::string p) {
#ifndef _WIN32
    std::replace(p.begin(), p.end(), '\\', '/');
#endif
    return p;
}

bool writable(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    const std::string path = fix_path(arg_str(ctx, argc, argv, i));
    if (I(ctx)->host.may_write(path)) return true;
    I(ctx)->host.console("blocked a write outside the allowed folder: " + path);
    return false;
}

bool is_absolute(const std::string& path) { return !path.empty() && (path[0] == '/' || path[0] == '\\' || path.find(':') != std::string::npos); }

std::string script_relative(JsEngine::Impl* e, const std::string& in) {
    std::string path = fix_path(in);
    return is_absolute(path) ? path : (e->includeDirs.empty() ? e->dir : e->includeDirs.back()) + path;
}

std::filesystem::path package_dir(JsEngine::Impl* e) {
    for (const std::string& file : e->files) {
        const std::filesystem::path dir = std::filesystem::path(fix_path(file)).parent_path();
        if (dir.parent_path().filename() == "packages") return dir;
    }
    return {};
}

Rect arg_rect(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    return Rect{ arg_int(ctx, argc, argv, i), arg_int(ctx, argc, argv, i + 1), arg_int(ctx, argc, argv, i + 2),
                 arg_int(ctx, argc, argv, i + 3) };
}

Graphics* graphics_of(JSValueConst v) { return static_cast<Graphics*>(JS_GetOpaque(v, g_grClass)); }

Canvas* canvas_or_throw(JSContext* ctx, JSValueConst self) {
    Graphics* g = graphics_of(self);
    Canvas* c = g ? g->canvas : nullptr;
    if (!c) JS_ThrowTypeError(ctx, "gr can only be used inside on_paint or between GetGraphics and ReleaseGraphics");
    return c;
}

FontSpec* font_arg(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    auto* f = i < argc ? static_cast<FontSpec*>(JS_GetOpaque(argv[i], g_fontClass)) : nullptr;
    if (!f) JS_ThrowTypeError(ctx, "argument %d is not a gdi.Font", i + 1);
    return f;
}

void fill(Canvas& c, const Rect& r, uint32_t argb) {
    const int a = argb_alpha(argb);
    if (a == 0 || r.empty()) return;
    if (a == 255) c.fill_rect(r, argb_color(argb));
    else c.fill_rect_alpha(r, argb_color(argb), a);
}

Color mix(Color a, Color b, double t) {
    auto m = [t](int x, int y) { return (int)std::lround(x + (y - x) * t); };
    return Color(m(a.r, b.r), m(a.g, b.g), m(a.b, b.b));
}

JSValue gr_FillSolidRect(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    fill(*c, arg_rect(ctx, argc, argv, 0), arg_u32(ctx, argc, argv, 4));
    return JS_UNDEFINED;
}

Rect intersect(const Rect& a, const Rect& b) {
    const int l = std::max(a.x, b.x), t = std::max(a.y, b.y), r = std::min(a.right(), b.right()), bt = std::min(a.bottom(), b.bottom());
    return Rect{ l, t, std::max(0, r - l), std::max(0, bt - t) };
}

template <typename F>
void with_alpha(JSContext* ctx, Canvas& c, uint32_t argb, Rect box, F&& draw) {
    const int a = argb_alpha(argb);
    if (a == 0) return;
    if (a == 255) {
        draw(c, 0.f, 0.f);
        return;
    }
    box = intersect(box, Rect{ 0, 0, c.width(), c.height() });
    if (box.empty()) return;
    JsHost& host = I(ctx)->host;
    const double s = c.device_scale() > 0 ? c.device_scale() : 1.0;
    pui::gfx::Pixels px = img::blank((int)std::lround(box.w * s), (int)std::lround(box.h * s));
    {
        std::unique_ptr<Canvas> off = host.pixels_canvas(px, s);
        if (!off) {
            draw(c, 0.f, 0.f);
            return;
        }
        draw(*off, (float)-box.x, (float)-box.y);
    }
    if (auto image = host.image_from_pixels(px))
        c.draw_image(*image, pui::gfx::RectF{ (float)box.x, (float)box.y, (float)box.w, (float)box.h },
                     pui::gfx::RectF{ 0, 0, (float)px.w, (float)px.h }, a, false, pui::gfx::Interp::Bilinear);
}

Rect bounds(const std::vector<pui::gfx::PointF>& pts, double pad) {
    if (pts.empty()) return {};
    float l = pts[0].x, t = pts[0].y, r = l, b = t;
    for (const auto& p : pts) {
        l = std::min(l, p.x);
        t = std::min(t, p.y);
        r = std::max(r, p.x);
        b = std::max(b, p.y);
    }
    const int x = (int)std::floor(l - pad), y = (int)std::floor(t - pad);
    return Rect{ x, y, (int)std::ceil(r + pad) - x + 1, (int)std::ceil(b + pad) - y + 1 };
}

std::vector<pui::gfx::PointF> shifted(std::vector<pui::gfx::PointF> pts, float dx, float dy) {
    for (auto& p : pts) {
        p.x += dx;
        p.y += dy;
    }
    return pts;
}

std::vector<pui::gfx::PointF> arg_points(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    std::vector<pui::gfx::PointF> pts;
    std::vector<double> flat;
    int64_t n = 0;
    if (i >= argc || !JS_IsArray(argv[i]) || JS_GetLength(ctx, argv[i], &n) != 0) return pts;
    for (int64_t k = 0; k < n; ++k) {
        JSValue v = JS_GetPropertyUint32(ctx, argv[i], (uint32_t)k);
        if (JS_IsArray(v)) {
            JSValue x = JS_GetPropertyUint32(ctx, v, 0), y = JS_GetPropertyUint32(ctx, v, 1);
            double dx = 0, dy = 0;
            JS_ToFloat64(ctx, &dx, x);
            JS_ToFloat64(ctx, &dy, y);
            flat.push_back(dx);
            flat.push_back(dy);
            JS_FreeValue(ctx, x);
            JS_FreeValue(ctx, y);
        } else {
            double d = 0;
            JS_ToFloat64(ctx, &d, v);
            flat.push_back(d);
        }
        JS_FreeValue(ctx, v);
    }
    for (size_t k = 0; k + 1 < flat.size(); k += 2) pts.push_back({ (float)flat[k], (float)flat[k + 1] });
    return pts;
}

void stroke(Canvas& c, const std::vector<pui::gfx::PointF>& pts, bool closed, double lw, Color col) {
    const size_t n = pts.size();
    if (n < 2) return;
    const size_t segs = closed ? n : n - 1;
    for (size_t i = 0; i < segs; ++i) {
        const pui::gfx::PointF a = pts[i], b = pts[(i + 1) % n];
        const double len = std::hypot(b.x - a.x, b.y - a.y);
        if (len == 0) continue;
        const double w = std::max(1.0, lw);
        const float nx = (float)(-(b.y - a.y) / len * w / 2), ny = (float)((b.x - a.x) / len * w / 2);
        const pui::gfx::PointF quad[4] = { { a.x + nx, a.y + ny }, { b.x + nx, b.y + ny }, { b.x - nx, b.y - ny }, { a.x - nx, a.y - ny } };
        c.fill_polygon(quad, 4, col);
    }
    if (lw > 2) {
        const int d = (int)std::lround(lw);
        for (size_t i = closed ? 0 : 1; i < (closed ? n : n - 1); ++i)
            c.fill_round_rect(Rect{ (int)std::lround(pts[i].x - lw / 2), (int)std::lround(pts[i].y - lw / 2), d, d }, d, d, col);
    }
}

std::vector<pui::gfx::PointF> ellipse_points(double x, double y, double w, double h) {
    std::vector<pui::gfx::PointF> pts;
    const int n = std::clamp((int)((w + h) / 2), 16, 128);
    for (int i = 0; i < n; ++i) {
        const double t = 2 * 3.14159265358979 * i / n;
        pts.push_back({ (float)(x + w / 2 + w / 2 * std::cos(t)), (float)(y + h / 2 + h / 2 * std::sin(t)) });
    }
    return pts;
}

std::vector<pui::gfx::PointF> round_rect_points(double x, double y, double w, double h, double rx, double ry) {
    rx = std::clamp(rx, 0.0, w / 2);
    ry = std::clamp(ry, 0.0, h / 2);
    std::vector<pui::gfx::PointF> pts;
    const double cx[4] = { x + w - rx, x + w - rx, x + rx, x + rx }, cy[4] = { y + ry, y + h - ry, y + h - ry, y + ry };
    for (int q = 0; q < 4; ++q)
        for (int i = 0; i <= 8; ++i) {
            const double t = 3.14159265358979 / 2 * (q - 1 + i / 8.0);
            pts.push_back({ (float)(cx[q] + rx * std::cos(t)), (float)(cy[q] + ry * std::sin(t)) });
        }
    return pts;
}

template <typename Points>
JSValue stroke_shape(JSContext* ctx, JSValueConst self, Points&& pts, bool closed, double lw, uint32_t argb) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    with_alpha(ctx, *c, argb, bounds(pts, lw / 2 + 1), [&](Canvas& cv, float dx, float dy) {
        stroke(cv, shifted(pts, dx, dy), closed, lw, argb_color(argb));
    });
    return JS_UNDEFINED;
}

JSValue gr_DrawRect(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    const Rect r0 = arg_rect(ctx, argc, argv, 0);
    const int lw = std::max(1, arg_int(ctx, argc, argv, 4, 1));
    const uint32_t argb = arg_u32(ctx, argc, argv, 5);
    with_alpha(ctx, *c, argb, Rect{ r0.x, r0.y, r0.w + 1, r0.h + 1 }, [&](Canvas& cv, float dx, float dy) {
        Rect r{ r0.x + (int)dx, r0.y + (int)dy, r0.w + 1, r0.h + 1 };
        for (int i = 0; i < lw && !r.empty(); ++i) {
            cv.frame_rect(r, argb_color(argb));
            r = Rect{ r.x + 1, r.y + 1, r.w - 2, r.h - 2 };
        }
    });
    return JS_UNDEFINED;
}

JSValue gr_DrawLine(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const std::vector<pui::gfx::PointF> pts = { { (float)arg_num(ctx, argc, argv, 0), (float)arg_num(ctx, argc, argv, 1) },
                                                { (float)arg_num(ctx, argc, argv, 2), (float)arg_num(ctx, argc, argv, 3) } };
    return stroke_shape(ctx, self, pts, false, arg_num(ctx, argc, argv, 4, 1), arg_u32(ctx, argc, argv, 5));
}

JSValue fill_round(JSContext* ctx, JSValueConst self, const Rect& r, int dw, int dh, uint32_t argb) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    if (r.empty()) return JS_UNDEFINED;
    with_alpha(ctx, *c, argb, r, [&](Canvas& cv, float dx, float dy) {
        cv.fill_round_rect(Rect{ r.x + (int)dx, r.y + (int)dy, r.w, r.h }, dw, dh, argb_color(argb));
    });
    return JS_UNDEFINED;
}

JSValue gr_FillRoundRect(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const Rect r = arg_rect(ctx, argc, argv, 0);
    return fill_round(ctx, self, r, std::min(r.w, 2 * arg_int(ctx, argc, argv, 4)), std::min(r.h, 2 * arg_int(ctx, argc, argv, 5)),
                      arg_u32(ctx, argc, argv, 6));
}

JSValue gr_FillEllipse(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const Rect r = arg_rect(ctx, argc, argv, 0);
    return fill_round(ctx, self, r, r.w, r.h, arg_u32(ctx, argc, argv, 4));
}

JSValue gr_DrawEllipse(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    return stroke_shape(ctx, self, ellipse_points(arg_num(ctx, argc, argv, 0), arg_num(ctx, argc, argv, 1), arg_num(ctx, argc, argv, 2), arg_num(ctx, argc, argv, 3)),
                        true, arg_num(ctx, argc, argv, 4, 1), arg_u32(ctx, argc, argv, 5));
}

JSValue gr_DrawRoundRect(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    return stroke_shape(ctx, self,
                        round_rect_points(arg_num(ctx, argc, argv, 0), arg_num(ctx, argc, argv, 1), arg_num(ctx, argc, argv, 2),
                                          arg_num(ctx, argc, argv, 3), arg_num(ctx, argc, argv, 4), arg_num(ctx, argc, argv, 5)),
                        true, arg_num(ctx, argc, argv, 6, 1), arg_u32(ctx, argc, argv, 7));
}

JSValue gr_DrawPolygon(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    return stroke_shape(ctx, self, arg_points(ctx, argc, argv, 2), true, arg_num(ctx, argc, argv, 1, 1), arg_u32(ctx, argc, argv, 0));
}

JSValue gr_FillPolygon(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    const auto pts = arg_points(ctx, argc, argv, 2);
    const uint32_t argb = arg_u32(ctx, argc, argv, 0);
    if (pts.size() >= 3)
        with_alpha(ctx, *c, argb, bounds(pts, 1), [&](Canvas& cv, float dx, float dy) {
            const auto moved = shifted(pts, dx, dy);
            cv.fill_polygon(moved.data(), (int)moved.size(), argb_color(argb));
        });
    return JS_UNDEFINED;
}

JSValue gr_FillGradRect(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    const Rect r = arg_rect(ctx, argc, argv, 0);
    if (r.empty()) return JS_UNDEFINED;
    const double angle = std::fmod(std::fmod(arg_num(ctx, argc, argv, 4), 360) + 360, 360);
    const uint32_t from = arg_u32(ctx, argc, argv, 5), to = arg_u32(ctx, argc, argv, 6);
    const double focus = arg_num(ctx, argc, argv, 7, 1.0);
    const bool square = std::fmod(angle, 90.0) == 0;
    if (argb_alpha(from) < 255 || argb_alpha(to) < 255 || focus < 1 || !square) {
        if (argb_alpha(from) == 0 && argb_alpha(to) == 0) return JS_UNDEFINED;
        const Rect box = intersect(r, Rect{ 0, 0, c->width(), c->height() });
        if (box.empty()) return JS_UNDEFINED;
        pui::gfx::Pixels px = img::gradient(r.w, r.h, angle, from, to, focus);
        pui::gfx::Pixels part = img::crop(px, box.x - r.x, box.y - r.y, box.w, box.h);
        if (auto image = I(ctx)->host.image_from_pixels(part))
            c->draw_image(*image, pui::gfx::RectF{ (float)box.x, (float)box.y, (float)box.w, (float)box.h },
                          pui::gfx::RectF{ 0, 0, (float)box.w, (float)box.h }, 255, false, pui::gfx::Interp::Bilinear);
        return JS_UNDEFINED;
    }
    Color a = argb_color(from), b = argb_color(to);
    if (angle >= 45 && angle < 135) c->gradient_v(r, a, b);
    else if (angle >= 225 && angle < 315) c->gradient_v(r, b, a);
    else {
        if (angle >= 135 && angle < 225) std::swap(a, b);
        for (int x = 0; x < r.w; ++x)
            c->fill_rect(Rect{ r.x + x, r.y, 1, r.h }, mix(a, b, r.w > 1 ? (double)x / (r.w - 1) : 0));
    }
    return JS_UNDEFINED;
}

JSValue draw_text(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, unsigned flags, bool alpha,
                  uint32_t dt = 0, bool gdi = false, uint32_t line = 0) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    FontSpec* f = font_arg(ctx, argc, argv, 1);
    if (!f) return JS_EXCEPTION;
    const std::string text = arg_str(ctx, argc, argv, 0);
    Rect r = arg_rect(ctx, argc, argv, 3);
    if (dt & (DT_CALCRECT_ | DT_BOTTOM_)) {
        c->set_font(*f);
        const Rect adjusted = dt_text_rect(r, dt, c->text_height(text, r.w, flags & ~pui::gfx::kVCenter));
        if (adjusted.y != r.y || adjusted.h != r.h) flags &= ~pui::gfx::kVCenter;
        r = adjusted;
    } else if ((line == 1 || line == 2) && !(flags & pui::gfx::kSingleLine)) {
        c->set_font(*f);
        const int h = c->text_height(text, r.w, flags & ~pui::gfx::kVCenter);
        if (h < r.h) {
            r.y += line == 1 ? (r.h - h) / 2 : r.h - h;
            r.h = h;
            flags &= ~pui::gfx::kVCenter;
        }
    }
    const uint32_t argb = alpha ? arg_u32(ctx, argc, argv, 2) : (arg_u32(ctx, argc, argv, 2) | 0xFF000000u);
    with_alpha(ctx, *c, argb, r, [&](Canvas& cv, float dx, float dy) {
        cv.set_font(*f);
        cv.draw_text(text, Rect{ r.x + (int)dx, r.y + (int)dy, r.w, r.h }, flags, argb_color(argb));
    });
    if (!gdi) return JS_UNDEFINED;
    const int chars = (int)std::count_if(text.begin(), text.end(), [](char ch) { return ((unsigned char)ch & 0xC0) != 0x80; });
    JSValue out = JS_NewArray(ctx);
    int i = 0;
    for (const int v : { r.x, r.y, r.x + r.w, r.y + r.h, chars }) JS_SetPropertyUint32(ctx, out, i++, JS_NewInt32(ctx, v));
    return out;
}

JSValue gr_DrawString(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const uint32_t sf = arg_u32(ctx, argc, argv, 7);
    return draw_text(ctx, self, argc, argv, string_format_to_text_flags(sf), true, 0, false, (sf >> 24) & 0xf);
}

JSValue gr_GdiDrawText(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const uint32_t dt = arg_u32(ctx, argc, argv, 7);
    return draw_text(ctx, self, argc, argv, dt_to_text_flags(dt), false, dt, true);
}

JSValue gr_CalcTextWidth(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    FontSpec* f = font_arg(ctx, argc, argv, 1);
    if (!f) return JS_EXCEPTION;
    c->set_font(*f);
    return JS_NewInt32(ctx, c->text_width(arg_str(ctx, argc, argv, 0)));
}

JSValue gr_CalcTextHeight(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    FontSpec* f = font_arg(ctx, argc, argv, 1);
    if (!f) return JS_EXCEPTION;
    c->set_font(*f);
    return JS_NewInt32(ctx, c->text_height(arg_str(ctx, argc, argv, 0), 1 << 20, pui::gfx::kSingleLine));
}

JSValue draw_bitmap(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv, int alphaArg) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    auto* b = argc > 0 ? bitmap_of(argv[0]) : nullptr;
    if (!b) return JS_ThrowTypeError(ctx, "argument 1 is not a GdiBitmap");
    if (!*b) return JS_UNDEFINED;
    const pui::gfx::ImagePtr& ip = drawable(ctx, **b);
    if (!ip) return JS_UNDEFINED;
    const pui::gfx::Image& img = *ip;
    auto f = [&](int i, double def) { return (float)arg_num(ctx, argc, argv, i, def); };
    const pui::gfx::RectF dst{ f(1, 0), f(2, 0), f(3, (float)img.width()), f(4, (float)img.height()) };
    const pui::gfx::RectF src{ f(5, 0), f(6, 0), f(7, (float)img.width()), f(8, (float)img.height()) };
    const int alpha = std::clamp(arg_int(ctx, argc, argv, alphaArg, 255), 0, 255);
    if (dst.w > 0 && dst.h > 0 && src.w > 0 && src.h > 0 && alpha > 0) c->draw_image(img, dst, src, alpha, false, pui::gfx::Interp::High);
    return JS_UNDEFINED;
}

JSValue gr_DrawImage(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) { return draw_bitmap(ctx, self, argc, argv, 10); }
JSValue gr_GdiDrawBitmap(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) { return draw_bitmap(ctx, self, argc, argv, 99); }
JSValue gr_GdiAlphaBlend(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) { return draw_bitmap(ctx, self, argc, argv, 9); }

JSValue gr_noop(JSContext*, JSValueConst, int, JSValueConst*) { return JS_UNDEFINED; }

std::vector<std::pair<std::string, int>> wrap_lines(Canvas& c, const std::string& text, int maxWidth) {
    std::vector<std::pair<std::string, int>> out;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t nl = text.find('\n', start);
        std::string para = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (!para.empty() && para.back() == '\r') para.pop_back();
        std::string line;
        size_t i = 0;
        while (i <= para.size()) {
            size_t sp = para.find(' ', i);
            if (sp == std::string::npos) sp = para.size();
            const std::string word = para.substr(i, sp - i);
            const std::string cand = line.empty() ? word : line + " " + word;
            if (!line.empty() && c.text_width(cand) > maxWidth) {
                out.emplace_back(line, c.text_width(line));
                line = word;
            } else {
                line = cand;
            }
            i = sp + 1;
        }
        out.emplace_back(line, c.text_width(line));
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return out;
}

JSValue gr_EstimateLineWrap(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    FontSpec* f = font_arg(ctx, argc, argv, 1);
    if (!f) return JS_EXCEPTION;
    c->set_font(*f);
    const auto lines = wrap_lines(*c, arg_str(ctx, argc, argv, 0), std::max(1, arg_int(ctx, argc, argv, 2, 1)));
    JSValue arr = JS_NewArray(ctx);
    uint32_t k = 0;
    for (const auto& [text, width] : lines) {
        JS_SetPropertyUint32(ctx, arr, k++, new_string(ctx, text));
        JS_SetPropertyUint32(ctx, arr, k++, JS_NewInt32(ctx, width));
    }
    return arr;
}

JSValue gr_MeasureString(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Canvas* c = canvas_or_throw(ctx, self);
    if (!c) return JS_EXCEPTION;
    FontSpec* f = font_arg(ctx, argc, argv, 1);
    if (!f) return JS_EXCEPTION;
    c->set_font(*f);
    const std::string text = arg_str(ctx, argc, argv, 0);
    const double x = arg_num(ctx, argc, argv, 2), y = arg_num(ctx, argc, argv, 3);
    const int asked = arg_int(ctx, argc, argv, 4, 0), w = asked > 0 ? asked : 1 << 20;
    const auto lines = wrap_lines(*c, text, w);
    const int lineH = c->text_height("Ag", 1 << 20, pui::gfx::kSingleLine);
    int width = 0;
    for (const auto& l : lines) width = std::max(width, std::min(l.second, w));
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "X", JS_NewFloat64(ctx, x));
    JS_SetPropertyStr(ctx, o, "Y", JS_NewFloat64(ctx, y));
    set_int(ctx, o, "Width", width);
    set_int(ctx, o, "Height", lineH * (int)lines.size());
    set_int(ctx, o, "Lines", (int)lines.size());
    set_int(ctx, o, "Chars", (int)std::count_if(text.begin(), text.end(), [](char ch) { return ((unsigned char)ch & 0xC0) != 0x80; }));
    return o;
}

const JSCFunctionListEntry kGrFuncs[] = {
    JS_CFUNC_DEF("FillSolidRect", 5, gr_FillSolidRect),
    JS_CFUNC_DEF("DrawRect", 6, gr_DrawRect),
    JS_CFUNC_DEF("DrawLine", 6, gr_DrawLine),
    JS_CFUNC_DEF("FillRoundRect", 7, gr_FillRoundRect),
    JS_CFUNC_DEF("FillEllipse", 5, gr_FillEllipse),
    JS_CFUNC_DEF("FillGradRect", 7, gr_FillGradRect),
    JS_CFUNC_DEF("DrawString", 7, gr_DrawString),
    JS_CFUNC_DEF("GdiDrawText", 7, gr_GdiDrawText),
    JS_CFUNC_DEF("CalcTextWidth", 2, gr_CalcTextWidth),
    JS_CFUNC_DEF("CalcTextHeight", 2, gr_CalcTextHeight),
    JS_CFUNC_DEF("DrawImage", 9, gr_DrawImage),
    JS_CFUNC_DEF("DrawEllipse", 6, gr_DrawEllipse),
    JS_CFUNC_DEF("DrawRoundRect", 8, gr_DrawRoundRect),
    JS_CFUNC_DEF("DrawPolygon", 3, gr_DrawPolygon),
    JS_CFUNC_DEF("FillPolygon", 3, gr_FillPolygon),
    JS_CFUNC_DEF("EstimateLineWrap", 3, gr_EstimateLineWrap),
    JS_CFUNC_DEF("MeasureString", 7, gr_MeasureString),
    JS_CFUNC_DEF("GdiDrawBitmap", 9, gr_GdiDrawBitmap),
    JS_CFUNC_DEF("GdiAlphaBlend", 10, gr_GdiAlphaBlend),
    JS_CFUNC_DEF("SetSmoothingMode", 1, gr_noop),
    JS_CFUNC_DEF("SetTextRenderingHint", 1, gr_noop),
    JS_CFUNC_DEF("SetInterpolationMode", 1, gr_noop),
};

void font_finalizer(JSRuntime*, JSValueConst val) { delete static_cast<FontSpec*>(JS_GetOpaque(val, g_fontClass)); }

JSValue font_Name(JSContext* ctx, JSValueConst self) {
    auto* f = static_cast<FontSpec*>(JS_GetOpaque(self, g_fontClass));
    return f ? JS_NewStringLen(ctx, f->face.data(), f->face.size()) : JS_UNDEFINED;
}

JSValue font_Size(JSContext* ctx, JSValueConst self) {
    auto* f = static_cast<FontSpec*>(JS_GetOpaque(self, g_fontClass));
    return f ? JS_NewFloat64(ctx, f->size) : JS_UNDEFINED;
}

JSValue font_Style(JSContext* ctx, JSValueConst self) {
    auto* f = static_cast<FontSpec*>(JS_GetOpaque(self, g_fontClass));
    if (!f) return JS_UNDEFINED;
    return JS_NewInt32(ctx, (f->bold ? kFontBold : 0) | (f->italic ? kFontItalic : 0) |
                                (f->underline ? kFontUnderline : 0));
}

const JSCFunctionListEntry kFontFuncs[] = {
    JS_CGETSET_DEF("Name", font_Name, nullptr),
    JS_CGETSET_DEF("Size", font_Size, nullptr),
    JS_CGETSET_DEF("Style", font_Style, nullptr),
};

JSValue gdi_Font(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JSValue obj = JS_NewObjectClass(ctx, (int)g_fontClass);
    if (JS_IsException(obj)) return obj;
    JS_SetOpaque(obj, new FontSpec(font_spec(arg_str(ctx, argc, argv, 0), (float)arg_num(ctx, argc, argv, 1, 12),
                                             arg_int(ctx, argc, argv, 2))));
    return obj;
}

void tf_finalizer(JSRuntime*, JSValueConst val) { delete static_cast<std::string*>(JS_GetOpaque(val, g_tfClass)); }

JSValue tf_Eval(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    auto* expr = static_cast<std::string*>(JS_GetOpaque(self, g_tfClass));
    if (!expr) return JS_ThrowTypeError(ctx, "not a TitleFormat object");
    const std::string out = I(ctx)->host.titleformat(*expr);
    return JS_NewStringLen(ctx, out.data(), out.size());
}

TrackPtr* handle_of(JSValueConst v) { return static_cast<TrackPtr*>(JS_GetOpaque(v, g_handleClass)); }
Tracks* list_of(JSValueConst v) { return static_cast<Tracks*>(JS_GetOpaque(v, g_listClass)); }
BitmapPtr* bitmap_of(JSValueConst v) { return static_cast<BitmapPtr*>(JS_GetOpaque(v, g_bitmapClass)); }

JSValue new_handle(JSContext* ctx, const TrackPtr& t) {
    if (!t) return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, (int)g_handleClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, new TrackPtr(t));
    return obj;
}

JSValue new_list(JSContext* ctx, Tracks tracks) {
    JSValue obj = JS_NewObjectClass(ctx, (int)g_listClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, new Tracks(std::move(tracks)));
    return obj;
}

JSValue new_bitmap(JSContext* ctx, BitmapPtr b) {
    JSValue obj = JS_NewObjectClass(ctx, (int)g_bitmapClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, new BitmapPtr(std::move(b)));
    return obj;
}

JSValue new_bitmap(JSContext* ctx, const pui::gfx::ImagePtr& img, std::string path = {}) {
    if (!img) return JS_NULL;
    auto b = std::make_shared<Bitmap>();
    b->image = img;
    b->path = std::move(path);
    return new_bitmap(ctx, std::move(b));
}

JSValue new_bitmap(JSContext* ctx, pui::gfx::Pixels px) {
    auto b = std::make_shared<Bitmap>();
    b->px = std::make_shared<pui::gfx::Pixels>(std::move(px));
    return new_bitmap(ctx, std::move(b));
}

Bitmap* bitmap_arg(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    BitmapPtr* b = i < argc ? bitmap_of(argv[i]) : nullptr;
    if (!b || !*b) JS_ThrowTypeError(ctx, "argument %d is not a GdiBitmap", i + 1);
    return b && *b ? b->get() : nullptr;
}

pui::gfx::Pixels* pixels_of(JSContext* ctx, Bitmap& b) {
    if (!b.px) {
        auto px = std::make_shared<pui::gfx::Pixels>();
        if (!b.image || !I(ctx)->host.image_pixels(*b.image, *px)) {
            throw_api_error(ctx, "can't read the bitmap's pixels");
            return nullptr;
        }
        b.px = std::move(px);
    }
    return b.px.get();
}

const pui::gfx::ImagePtr& drawable(JSContext* ctx, Bitmap& b) {
    if (!b.image && b.px) b.image = I(ctx)->host.image_from_pixels(*b.px);
    return b.image;
}

int bitmap_width(const Bitmap& b) { return b.px ? b.px->w : b.image ? b.image->width() : 0; }
int bitmap_height(const Bitmap& b) { return b.px ? b.px->h : b.image ? b.image->height() : 0; }

TrackPtr arg_track(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    TrackPtr* t = i < argc ? handle_of(argv[i]) : nullptr;
    if (!t) JS_ThrowTypeError(ctx, "argument %d is not an FbMetadbHandle", i + 1);
    return t ? *t : nullptr;
}

Tracks* arg_tracks(JSContext* ctx, int argc, JSValueConst* argv, int i) {
    Tracks* l = i < argc ? list_of(argv[i]) : nullptr;
    if (!l) JS_ThrowTypeError(ctx, "argument %d is not an FbMetadbHandleList", i + 1);
    return l;
}

void handle_finalizer(JSRuntime*, JSValueConst val) { delete handle_of(val); }
void list_finalizer(JSRuntime*, JSValueConst val) { delete list_of(val); }

int list_index_property(JSContext* ctx, JSPropertyDescriptor* desc, JSValueConst obj, JSAtom prop) {
    Tracks* l = list_of(obj);
    const char* name = l ? JS_AtomToCString(ctx, prop) : nullptr;
    if (!name) return 0;
    long long i = -1;
    if (name[0] >= '0' && name[0] <= '9' && (name[0] != '0' || name[1] == 0) && std::strlen(name) < 10) {
        i = 0;
        for (const char* c = name; *c; ++c) i = (*c >= '0' && *c <= '9' && i >= 0) ? i * 10 + (*c - '0') : -1;
    }
    JS_FreeCString(ctx, name);
    if (i < 0 || i >= (long long)l->size()) return 0;
    if (desc) {
        desc->flags = JS_PROP_ENUMERABLE;
        desc->value = new_handle(ctx, (*l)[(size_t)i]);
        desc->getter = JS_UNDEFINED;
        desc->setter = JS_UNDEFINED;
    }
    return 1;
}

JSClassExoticMethods kListExotic = { list_index_property, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
void bitmap_finalizer(JSRuntime*, JSValueConst val) { delete bitmap_of(val); }
void graphics_finalizer(JSRuntime*, JSValueConst val) { delete graphics_of(val); }

TrackInfo* info_of(JSValueConst v) { return static_cast<TrackInfo*>(JS_GetOpaque(v, g_infoClass)); }
void info_finalizer(JSRuntime*, JSValueConst val) { delete info_of(val); }

std::string lower_ascii(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

template <typename List>
int find_name(const List& list, const std::string& name) {
    const std::string want = lower_ascii(name);
    for (size_t i = 0; i < list.size(); ++i)
        if (lower_ascii(list[i].first) == want) return (int)i;
    return -1;
}

JSValue info_MetaCount(JSContext* ctx, JSValueConst self) {
    TrackInfo* f = info_of(self);
    return JS_NewInt32(ctx, f ? (int)f->meta.size() : 0);
}

JSValue info_InfoCount(JSContext* ctx, JSValueConst self) {
    TrackInfo* f = info_of(self);
    return JS_NewInt32(ctx, f ? (int)f->info.size() : 0);
}

JSValue info_MetaFind(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackInfo* f = info_of(self);
    return JS_NewInt32(ctx, f ? find_name(f->meta, arg_str(ctx, argc, argv, 0)) : -1);
}

JSValue info_InfoFind(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackInfo* f = info_of(self);
    return JS_NewInt32(ctx, f ? find_name(f->info, arg_str(ctx, argc, argv, 0)) : -1);
}

JSValue info_MetaName(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackInfo* f = info_of(self);
    const int i = arg_int(ctx, argc, argv, 0, -1);
    if (!f || i < 0 || i >= (int)f->meta.size()) return JS_ThrowRangeError(ctx, "index %d is out of range", i);
    return new_string(ctx, f->meta[(size_t)i].first);
}

JSValue info_MetaValueCount(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackInfo* f = info_of(self);
    const int i = arg_int(ctx, argc, argv, 0, -1);
    if (!f || i < 0 || i >= (int)f->meta.size()) return JS_ThrowRangeError(ctx, "index %d is out of range", i);
    return JS_NewInt32(ctx, (int)f->meta[(size_t)i].second.size());
}

JSValue info_MetaValue(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackInfo* f = info_of(self);
    const int i = arg_int(ctx, argc, argv, 0, -1), v = arg_int(ctx, argc, argv, 1, 0);
    if (!f || i < 0 || i >= (int)f->meta.size() || v < 0 || v >= (int)f->meta[(size_t)i].second.size())
        return JS_ThrowRangeError(ctx, "index %d, %d is out of range", i, v);
    return new_string(ctx, f->meta[(size_t)i].second[(size_t)v]);
}

template <bool Value>
JSValue info_InfoItem(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackInfo* f = info_of(self);
    const int i = arg_int(ctx, argc, argv, 0, -1);
    if (!f || i < 0 || i >= (int)f->info.size()) return JS_ThrowRangeError(ctx, "index %d is out of range", i);
    return new_string(ctx, Value ? f->info[(size_t)i].second : f->info[(size_t)i].first);
}

const JSCFunctionListEntry kInfoFuncs[] = {
    JS_CGETSET_DEF("MetaCount", info_MetaCount, nullptr),
    JS_CGETSET_DEF("InfoCount", info_InfoCount, nullptr),
    JS_CFUNC_DEF("MetaFind", 1, info_MetaFind),
    JS_CFUNC_DEF("InfoFind", 1, info_InfoFind),
    JS_CFUNC_DEF("MetaName", 1, info_MetaName),
    JS_CFUNC_DEF("MetaValueCount", 1, info_MetaValueCount),
    JS_CFUNC_DEF("MetaValue", 2, info_MetaValue),
    JS_CFUNC_DEF("InfoName", 1, info_InfoItem<false>),
    JS_CFUNC_DEF("InfoValue", 1, info_InfoItem<true>),
};

JSValue handle_GetFileInfo(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    TrackPtr* t = handle_of(self);
    if (!t) return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, (int)g_infoClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, new TrackInfo(I(ctx)->host.track_info(*t)));
    return obj;
}

JSValue handle_Length(JSContext* ctx, JSValueConst self) {
    TrackPtr* t = handle_of(self);
    return JS_NewFloat64(ctx, t ? I(ctx)->host.track_info(*t).length : 0);
}

JSValue handle_SubSong(JSContext* ctx, JSValueConst self) {
    TrackPtr* t = handle_of(self);
    return JS_NewInt32(ctx, t ? (int)I(ctx)->host.track_info(*t).subsong : 0);
}

JSValue handle_LastModified(JSContext* ctx, JSValueConst self) {
    TrackPtr* t = handle_of(self);
    return JS_NewFloat64(ctx, t ? I(ctx)->host.track_info(*t).modified : 0);
}

JSValue handle_FileSize(JSContext* ctx, JSValueConst self) {
    TrackPtr* t = handle_of(self);
    return JS_NewFloat64(ctx, t ? (double)I(ctx)->host.track_info(*t).size : -1);
}

JSValue noop(JSContext*, JSValueConst, int, JSValueConst*) { return JS_UNDEFINED; }

JSValue list_Insert(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    TrackPtr t = arg_track(ctx, argc, argv, 1);
    if (!l || !t) return JS_EXCEPTION;
    const size_t at = (size_t)std::clamp(arg_int(ctx, argc, argv, 0), 0, (int)l->size());
    l->insert(l->begin() + (std::ptrdiff_t)at, t);
    return JS_NewInt32(ctx, (int)at);
}

JSValue list_InsertRange(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    Tracks* other = arg_tracks(ctx, argc, argv, 1);
    if (!l || !other) return JS_EXCEPTION;
    const Tracks copy = *other;
    const size_t at = (size_t)std::clamp(arg_int(ctx, argc, argv, 0), 0, (int)l->size());
    l->insert(l->begin() + (std::ptrdiff_t)at, copy.begin(), copy.end());
    return JS_UNDEFINED;
}

int index_in(JSContext* ctx, const Tracks& l, const TrackPtr& t) {
    for (size_t i = 0; i < l.size(); ++i)
        if (l[i] == t || I(ctx)->host.same_track(l[i], t)) return (int)i;
    return -1;
}

JSValue list_Find(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!l || !t) return JS_EXCEPTION;
    return JS_NewInt32(ctx, index_in(ctx, *l, t));
}

JSValue list_Remove(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!l || !t) return JS_EXCEPTION;
    const int i = index_in(ctx, *l, t);
    if (i >= 0) l->erase(l->begin() + i);
    return JS_UNDEFINED;
}

JSValue list_RemoveById(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    const int i = arg_int(ctx, argc, argv, 0, -1);
    if (!l || i < 0 || i >= (int)l->size()) return JS_ThrowRangeError(ctx, "index %d is out of range", i);
    l->erase(l->begin() + i);
    return JS_UNDEFINED;
}

JSValue list_RemoveRange(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    if (!l) return JS_UNDEFINED;
    const int from = std::clamp(arg_int(ctx, argc, argv, 0), 0, (int)l->size());
    const int n = std::clamp(arg_int(ctx, argc, argv, 1), 0, (int)l->size() - from);
    l->erase(l->begin() + from, l->begin() + from + n);
    return JS_UNDEFINED;
}

JSValue list_RemoveAll(JSContext*, JSValueConst self, int, JSValueConst*) {
    if (Tracks* l = list_of(self)) l->clear();
    return JS_UNDEFINED;
}

template <int Op>
JSValue list_Combine(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    Tracks* other = arg_tracks(ctx, argc, argv, 0);
    if (!l || !other) return JS_EXCEPTION;
    const Tracks b = *other;
    Tracks out;
    for (const auto& t : *l)
        if ((index_in(ctx, b, t) >= 0) == (Op == 0) || Op == 1) out.push_back(t);
    if (Op == 1)
        for (const auto& t : b)
            if (index_in(ctx, out, t) < 0) out.push_back(t);
    *l = std::move(out);
    return JS_UNDEFINED;
}

std::vector<int> sorted_order(const std::vector<std::string>& keys, int direction) {
    std::vector<int> idx(keys.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = (int)i;
    std::vector<std::string> low(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) low[i] = lower_ascii(keys[i]);
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return direction < 0 ? low[(size_t)b] < low[(size_t)a] : low[(size_t)a] < low[(size_t)b]; });
    return idx;
}

void order_by_keys(Tracks& l, const std::vector<std::string>& keys, int direction) {
    Tracks out;
    out.reserve(l.size());
    for (int i : sorted_order(keys, direction)) out.push_back(l[(size_t)i]);
    l = std::move(out);
}

JSValue list_OrderByFormat(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    auto* expr = argc > 0 ? static_cast<std::string*>(JS_GetOpaque(argv[0], g_tfClass)) : nullptr;
    if (!l) return JS_UNDEFINED;
    if (!expr) return JS_ThrowTypeError(ctx, "argument 1 is not an FbTitleFormat");
    order_by_keys(*l, I(ctx)->host.format_tracks(*expr, *l), arg_int(ctx, argc, argv, 1, 1));
    return JS_UNDEFINED;
}

template <bool Relative>
JSValue list_OrderByPath(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    Tracks* l = list_of(self);
    if (!l) return JS_UNDEFINED;
    std::vector<std::string> keys;
    for (const auto& t : *l) keys.push_back(Relative ? I(ctx)->host.library_relative_path(t) : I(ctx)->host.path_sort_key(t));
    order_by_keys(*l, keys, 1);
    return JS_UNDEFINED;
}

JSValue list_GetLibraryRelativePaths(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    Tracks* l = list_of(self);
    JSValue arr = JS_NewArray(ctx);
    if (l)
        for (uint32_t i = 0; i < l->size(); ++i) JS_SetPropertyUint32(ctx, arr, i, new_string(ctx, I(ctx)->host.library_relative_path((*l)[i])));
    return arr;
}

bool json_tags(JSContext* ctx, JSValueConst obj, JsHost::TagSet& out) {
    JSPropertyEnum* props = nullptr;
    uint32_t n = 0;
    if (!JS_IsObject(obj) || JS_IsArray(obj) || JS_GetOwnPropertyNames(ctx, &props, &n, obj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) != 0) return false;
    for (uint32_t i = 0; i < n; ++i) {
        const char* key = JS_AtomToCString(ctx, props[i].atom);
        JSValue v = JS_GetProperty(ctx, obj, props[i].atom);
        std::vector<std::string> values;
        if (JS_IsArray(v)) {
            int64_t len = 0;
            JS_GetLength(ctx, v, &len);
            for (int64_t k = 0; k < len; ++k) {
                JSValue e = JS_GetPropertyUint32(ctx, v, (uint32_t)k);
                const std::string s = to_string(ctx, e);
                if (!s.empty()) values.push_back(s);
                JS_FreeValue(ctx, e);
            }
        } else if (!JS_IsUndefined(v) && !JS_IsNull(v)) {
            const std::string s = to_string(ctx, v);
            if (!s.empty()) values.push_back(s);
        }
        if (key) out.emplace_back(key, std::move(values));
        JS_FreeCString(ctx, key);
        JS_FreeValue(ctx, v);
    }
    JS_FreePropertyEnum(ctx, props, n);
    return true;
}

JSValue list_UpdateFileInfoFromJSON(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    if (!l) return JS_EXCEPTION;
    const std::string text = arg_str(ctx, argc, argv, 0);
    JSValue json = JS_ParseJSON(ctx, text.data(), text.size(), "<UpdateFileInfoFromJSON>");
    if (JS_IsException(json)) return JS_EXCEPTION;
    std::vector<JsHost::TagSet> sets;
    bool ok = true;
    if (JS_IsArray(json)) {
        int64_t len = 0;
        JS_GetLength(ctx, json, &len);
        if (len != (int64_t)l->size()) ok = false;
        for (int64_t i = 0; ok && i < len; ++i) {
            JSValue e = JS_GetPropertyUint32(ctx, json, (uint32_t)i);
            sets.emplace_back();
            ok = json_tags(ctx, e, sets.back());
            JS_FreeValue(ctx, e);
        }
    } else {
        JsHost::TagSet one;
        ok = json_tags(ctx, json, one);
        sets.assign(l->size(), one);
    }
    JS_FreeValue(ctx, json);
    if (!ok) return JS_ThrowSyntaxError(ctx, "UpdateFileInfoFromJSON: expected an object, or an array with one object per item");
    I(ctx)->host.update_tags(*l, sets);
    return JS_UNDEFINED;
}

template <bool Size>
JSValue list_CalcTotal(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    Tracks* l = list_of(self);
    double total = 0;
    if (l)
        for (const auto& t : *l) {
            const TrackInfo info = I(ctx)->host.track_info(t);
            total += Size ? (double)std::max(0LL, info.size) : info.length;
        }
    return JS_NewFloat64(ctx, total);
}

JSValue handle_Path(JSContext* ctx, JSValueConst self) {
    TrackPtr* t = handle_of(self);
    if (!t) return JS_UNDEFINED;
    const std::string p = I(ctx)->host.track_display_path(*t);
    return JS_NewStringLen(ctx, p.data(), p.size());
}

JSValue handle_RawPath(JSContext* ctx, JSValueConst self) {
    TrackPtr* t = handle_of(self);
    if (!t) return JS_UNDEFINED;
    return new_string(ctx, I(ctx)->host.track_path(*t));
}

JSValue handle_Compare(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    TrackPtr* a = handle_of(self);
    TrackPtr* b = argc > 0 ? handle_of(argv[0]) : nullptr;
    return JS_NewBool(ctx, a && b && I(ctx)->host.same_track(*a, *b));
}

const JSCFunctionListEntry kHandleFuncs[] = {
    JS_CGETSET_DEF("Path", handle_Path, nullptr),
    JS_CGETSET_DEF("RawPath", handle_RawPath, nullptr),
    JS_CFUNC_DEF("Compare", 1, handle_Compare),
    JS_CFUNC_DEF("GetFileInfo", 0, handle_GetFileInfo),
    JS_CGETSET_DEF("Length", handle_Length, nullptr),
    JS_CGETSET_DEF("FileSize", handle_FileSize, nullptr),
    JS_CGETSET_DEF("SubSong", handle_SubSong, nullptr),
    JS_CGETSET_DEF("LastModified", handle_LastModified, nullptr),
    JS_CGETSET_DEF("FileCreated", handle_LastModified, nullptr),
    JS_CFUNC_DEF("RefreshStats", 0, noop),
};

JSValue list_Count(JSContext* ctx, JSValueConst self) {
    Tracks* l = list_of(self);
    return JS_NewInt32(ctx, l ? (int)l->size() : 0);
}

JSValue list_Item(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    const int i = arg_int(ctx, argc, argv, 0, -1);
    if (!l || i < 0 || i >= (int)l->size()) return JS_ThrowRangeError(ctx, "index %d is out of range", i);
    return new_handle(ctx, (*l)[(size_t)i]);
}

JSValue list_Add(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!l || !t) return JS_EXCEPTION;
    l->push_back(t);
    return JS_NewInt32(ctx, (int)l->size() - 1);
}

JSValue list_AddRange(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks* l = list_of(self);
    Tracks* other = arg_tracks(ctx, argc, argv, 0);
    if (!l || !other) return JS_EXCEPTION;
    const Tracks copy = *other;
    l->insert(l->end(), copy.begin(), copy.end());
    return JS_UNDEFINED;
}

JSValue list_Clone(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    Tracks* l = list_of(self);
    return new_list(ctx, l ? *l : Tracks());
}

JSValue list_Convert(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    Tracks* l = list_of(self);
    JSValue arr = JS_NewArray(ctx);
    if (l)
        for (uint32_t i = 0; i < l->size(); ++i) JS_SetPropertyUint32(ctx, arr, i, new_handle(ctx, (*l)[i]));
    return arr;
}

const JSCFunctionListEntry kListFuncs[] = {
    JS_CGETSET_DEF("Count", list_Count, nullptr),
    JS_CFUNC_DEF("Item", 1, list_Item),
    JS_CFUNC_DEF("Add", 1, list_Add),
    JS_CFUNC_DEF("AddRange", 1, list_AddRange),
    JS_CFUNC_DEF("Clone", 0, list_Clone),
    JS_CFUNC_DEF("Convert", 0, list_Convert),
    JS_CFUNC_DEF("Insert", 2, list_Insert),
    JS_CFUNC_DEF("InsertRange", 2, list_InsertRange),
    JS_CFUNC_DEF("Find", 1, list_Find),
    JS_CFUNC_DEF("BSearch", 1, list_Find),
    JS_CFUNC_DEF("Remove", 1, list_Remove),
    JS_CFUNC_DEF("RemoveById", 1, list_RemoveById),
    JS_CFUNC_DEF("RemoveRange", 2, list_RemoveRange),
    JS_CFUNC_DEF("RemoveAll", 0, list_RemoveAll),
    JS_CFUNC_DEF("MakeIntersection", 1, list_Combine<0>),
    JS_CFUNC_DEF("MakeUnion", 1, list_Combine<1>),
    JS_CFUNC_DEF("MakeDifference", 1, list_Combine<2>),
    JS_CFUNC_DEF("OrderByFormat", 2, list_OrderByFormat),
    JS_CFUNC_DEF("OrderByPath", 0, list_OrderByPath<false>),
    JS_CFUNC_DEF("OrderByRelativePath", 0, list_OrderByPath<true>),
    JS_CFUNC_DEF("Sort", 0, list_OrderByPath<false>),
    JS_CFUNC_DEF("GetLibraryRelativePaths", 0, list_GetLibraryRelativePaths),
    JS_CFUNC_DEF("CalcTotalDuration", 0, list_CalcTotal<false>),
    JS_CFUNC_DEF("CalcTotalSize", 0, list_CalcTotal<true>),
    JS_CFUNC_DEF("RefreshStats", 0, noop),
    JS_CFUNC_DEF("UpdateFileInfoFromJSON", 1, list_UpdateFileInfoFromJSON),
};

JSValue bitmap_Width(JSContext* ctx, JSValueConst self) {
    auto* b = bitmap_of(self);
    return JS_NewInt32(ctx, b && *b ? bitmap_width(**b) : 0);
}

JSValue bitmap_Height(JSContext* ctx, JSValueConst self) {
    auto* b = bitmap_of(self);
    return JS_NewInt32(ctx, b && *b ? bitmap_height(**b) : 0);
}

Bitmap* self_bitmap(JSContext* ctx, JSValueConst self) {
    BitmapPtr* b = bitmap_of(self);
    if (!b || !*b) JS_ThrowTypeError(ctx, "the GdiBitmap was disposed");
    return b && *b ? b->get() : nullptr;
}

JSValue bitmap_GetGraphics(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    BitmapPtr* bp = bitmap_of(self);
    if (!bp || !*bp) return JS_ThrowTypeError(ctx, "the GdiBitmap was disposed");
    pui::gfx::Pixels* px = pixels_of(ctx, **bp);
    if (!px) return JS_EXCEPTION;
    release_graphics((*bp)->open);
    auto g = std::make_unique<Graphics>();
    g->own = I(ctx)->host.pixels_canvas(*px, 1.0);
    if (!g->own) return throw_api_error(ctx, "GetGraphics: can't draw on this bitmap");
    g->canvas = g->own.get();
    g->target = *bp;
    (*bp)->open = g.get();
    (*bp)->image.reset();
    JSValue obj = JS_NewObjectClass(ctx, (int)g_grClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, g.release());
    return obj;
}

void release_graphics(Graphics* g) {
    if (!g || !g->own) return;
    g->canvas = nullptr;
    g->own.reset();
    if (g->target) {
        g->target->image.reset();
        if (g->target->open == g) g->target->open = nullptr;
    }
    g->target.reset();
}

Graphics::~Graphics() { release_graphics(this); }

JSValue bitmap_ReleaseGraphics(JSContext*, JSValueConst self, int argc, JSValueConst* argv) {
    Graphics* g = argc > 0 ? graphics_of(argv[0]) : nullptr;
    if (!g) {
        BitmapPtr* bp = bitmap_of(self);
        if (bp && *bp) g = (*bp)->open;
    }
    release_graphics(g);
    return JS_UNDEFINED;
}

template <typename F>
JSValue edit_pixels(JSContext* ctx, JSValueConst self, F&& f) {
    Bitmap* b = self_bitmap(ctx, self);
    if (!b) return JS_EXCEPTION;
    pui::gfx::Pixels* px = pixels_of(ctx, *b);
    if (!px) return JS_EXCEPTION;
    JSValue r = f(*px);
    b->image.reset();
    return r;
}

template <typename F>
JSValue derive_pixels(JSContext* ctx, JSValueConst self, F&& f) {
    Bitmap* b = self_bitmap(ctx, self);
    if (!b) return JS_EXCEPTION;
    pui::gfx::Pixels* px = pixels_of(ctx, *b);
    if (!px) return JS_EXCEPTION;
    return new_bitmap(ctx, f(*px));
}

JSValue bitmap_Clone(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    return derive_pixels(ctx, self, [&](const pui::gfx::Pixels& px) {
        return img::crop(px, arg_int(ctx, argc, argv, 0), arg_int(ctx, argc, argv, 1), arg_int(ctx, argc, argv, 2, px.w), arg_int(ctx, argc, argv, 3, px.h));
    });
}

JSValue bitmap_Resize(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const int w = arg_int(ctx, argc, argv, 0), h = arg_int(ctx, argc, argv, 1);
    if (w <= 0 || h <= 0) return JS_ThrowRangeError(ctx, "Resize: invalid size %dx%d", w, h);
    const bool nearest = arg_int(ctx, argc, argv, 2) == 5;
    return derive_pixels(ctx, self, [&](const pui::gfx::Pixels& px) { return img::resize(px, w, h, nearest); });
}

JSValue bitmap_ApplyMask(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Bitmap* mask = bitmap_arg(ctx, argc, argv, 0);
    if (!mask) return JS_EXCEPTION;
    pui::gfx::Pixels* mpx = pixels_of(ctx, *mask);
    if (!mpx) return JS_EXCEPTION;
    const pui::gfx::Pixels maskCopy = *mpx;
    return edit_pixels(ctx, self, [&](pui::gfx::Pixels& px) { return JS_NewBool(ctx, img::apply_mask(px, maskCopy)); });
}

JSValue bitmap_ApplyAlpha(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const int alpha = arg_int(ctx, argc, argv, 0, 255);
    return derive_pixels(ctx, self, [&](const pui::gfx::Pixels& px) {
        pui::gfx::Pixels out = px;
        img::apply_alpha(out, alpha);
        return out;
    });
}

JSValue bitmap_InvertColours(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    return derive_pixels(ctx, self, [&](const pui::gfx::Pixels& px) {
        pui::gfx::Pixels out = px;
        img::invert(out);
        return out;
    });
}

JSValue bitmap_RotateFlip(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const int mode = arg_int(ctx, argc, argv, 0);
    return edit_pixels(ctx, self, [&](pui::gfx::Pixels& px) {
        img::rotate_flip(px, mode);
        return JS_UNDEFINED;
    });
}

JSValue bitmap_StackBlur(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const int radius = arg_int(ctx, argc, argv, 0);
    return edit_pixels(ctx, self, [&](pui::gfx::Pixels& px) {
        img::stack_blur(px, radius);
        return JS_UNDEFINED;
    });
}

template <bool Json>
JSValue bitmap_GetColourScheme(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Bitmap* b = self_bitmap(ctx, self);
    if (!b) return JS_EXCEPTION;
    pui::gfx::Pixels* px = pixels_of(ctx, *b);
    if (!px) return JS_EXCEPTION;
    const auto scheme = img::colour_scheme(*px, arg_int(ctx, argc, argv, 0, 1));
    if (!Json) {
        JSValue arr = JS_NewArray(ctx);
        for (uint32_t i = 0; i < scheme.size(); ++i) JS_SetPropertyUint32(ctx, arr, i, JS_NewUint32(ctx, scheme[i].first));
        return arr;
    }
    std::string json = "[";
    for (size_t i = 0; i < scheme.size(); ++i) {
        char buf[96];
        snprintf(buf, sizeof buf, "%s{\"col\":%u,\"freq\":%.4f}", i ? "," : "", scheme[i].first, scheme[i].second);
        json += buf;
    }
    return new_string(ctx, json + "]");
}

JSValue bitmap_CreateRawBitmap(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    BitmapPtr* b = bitmap_of(self);
    if (!b || !*b) return JS_ThrowTypeError(ctx, "the GdiBitmap was disposed");
    return new_bitmap(ctx, *b);
}

JSValue bitmap_SaveAs(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Bitmap* b = self_bitmap(ctx, self);
    if (!b) return JS_EXCEPTION;
    const pui::gfx::ImagePtr& img = drawable(ctx, *b);
    return JS_NewBool(ctx, img && I(ctx)->host.save_png(*img, fix_path(arg_str(ctx, argc, argv, 0))));
}

JSValue bitmap_Dispose(JSContext*, JSValueConst self, int, JSValueConst*) {
    if (auto* b = bitmap_of(self)) b->reset();
    return JS_UNDEFINED;
}

const JSCFunctionListEntry kBitmapFuncs[] = {
    JS_CGETSET_DEF("Width", bitmap_Width, nullptr),
    JS_CGETSET_DEF("Height", bitmap_Height, nullptr),
    JS_CFUNC_DEF("Dispose", 0, bitmap_Dispose),
    JS_CFUNC_DEF("GetGraphics", 0, bitmap_GetGraphics),
    JS_CFUNC_DEF("ReleaseGraphics", 1, bitmap_ReleaseGraphics),
    JS_CFUNC_DEF("Clone", 4, bitmap_Clone),
    JS_CFUNC_DEF("Resize", 3, bitmap_Resize),
    JS_CFUNC_DEF("ApplyMask", 1, bitmap_ApplyMask),
    JS_CFUNC_DEF("ApplyAlpha", 1, bitmap_ApplyAlpha),
    JS_CFUNC_DEF("InvertColours", 0, bitmap_InvertColours),
    JS_CFUNC_DEF("RotateFlip", 1, bitmap_RotateFlip),
    JS_CFUNC_DEF("StackBlur", 1, bitmap_StackBlur),
    JS_CFUNC_DEF("GetColourScheme", 1, bitmap_GetColourScheme<false>),
    JS_CFUNC_DEF("GetColourSchemeJSON", 1, bitmap_GetColourScheme<true>),
    JS_CFUNC_DEF("CreateRawBitmap", 0, bitmap_CreateRawBitmap),
    JS_CFUNC_DEF("SaveAs", 2, bitmap_SaveAs),
};

JSValue tf_EvalWithMetadb(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    auto* expr = static_cast<std::string*>(JS_GetOpaque(self, g_tfClass));
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!expr || !t) return JS_EXCEPTION;
    const auto out = I(ctx)->host.format_tracks(*expr, { t });
    const std::string v = out.empty() ? std::string() : out[0];
    return JS_NewStringLen(ctx, v.data(), v.size());
}

JSValue tf_EvalWithMetadbs(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    auto* expr = static_cast<std::string*>(JS_GetOpaque(self, g_tfClass));
    Tracks* l = arg_tracks(ctx, argc, argv, 0);
    if (!expr || !l) return JS_EXCEPTION;
    const auto out = I(ctx)->host.format_tracks(*expr, *l);
    JSValue arr = JS_NewArray(ctx);
    for (uint32_t i = 0; i < out.size(); ++i) JS_SetPropertyUint32(ctx, arr, i, JS_NewStringLen(ctx, out[i].data(), out[i].size()));
    return arr;
}

const JSCFunctionListEntry kTfFuncs[] = {
    JS_CFUNC_DEF("Eval", 1, tf_Eval),
    JS_CFUNC_DEF("EvalWithMetadb", 1, tf_EvalWithMetadb),
    JS_CFUNC_DEF("EvalWithMetadbs", 1, tf_EvalWithMetadbs),
};

JSValue fb_TitleFormat(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JSValue obj = JS_NewObjectClass(ctx, (int)g_tfClass);
    if (JS_IsException(obj)) return obj;
    JS_SetOpaque(obj, new std::string(arg_str(ctx, argc, argv, 0)));
    return obj;
}

template <Playback P>
JSValue fb_playback(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    I(ctx)->host.playback(P);
    return JS_UNDEFINED;
}

JSValue fb_GetNowPlaying(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_handle(ctx, I(ctx)->host.now_playing()); }
JSValue fb_GetLibraryItems(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_list(ctx, I(ctx)->host.library_items()); }
JSValue fb_CreateHandleList(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_list(ctx, {}); }

JSValue fb_IsPlaying(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.is_playing()); }
JSValue fb_IsPaused(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.is_paused()); }
JSValue fb_PlaybackTime(JSContext* ctx, JSValueConst) { return JS_NewFloat64(ctx, I(ctx)->host.playback_time()); }
JSValue fb_SetPlaybackTime(JSContext* ctx, JSValueConst, JSValueConst v) {
    double t = 0;
    if (JS_ToFloat64(ctx, &t, v) == 0 && std::isfinite(t)) I(ctx)->host.seek(std::max(0.0, t));
    return JS_UNDEFINED;
}
JSValue fb_PlaybackLength(JSContext* ctx, JSValueConst) { return JS_NewFloat64(ctx, I(ctx)->host.playback_length()); }

JSValue console_log(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::string line;
    for (int i = 0; i < argc; ++i) {
        if (i) line += ' ';
        line += to_string(ctx, argv[i]);
    }
    I(ctx)->host.console(line);
    return JS_UNDEFINED;
}

struct MenuData;
using MenuPtr = std::shared_ptr<MenuData>;
struct MenuData {
    struct Entry {
        MenuItem item;
        MenuPtr sub;
        std::weak_ptr<MenuData> loop;
        MenuPtr child() const { return sub ? sub : loop.lock(); }
    };
    std::vector<Entry> entries;
};

constexpr uint32_t kMfGrayed = 0x1, kMfDisabled = 0x2, kMfChecked = 0x8, kMfPopup = 0x10, kMfRadioCheck = 0x200, kMfSeparator = 0x800;
constexpr int kMenuDepth = 16;

MenuPtr* menu_of(JSValueConst v) { return static_cast<MenuPtr*>(JS_GetOpaque(v, g_menuClass)); }
void menu_finalizer(JSRuntime*, JSValueConst val) { delete menu_of(val); }

struct MenuManager {
    MenuSourcePtr source;
    bool main = false;
};
MenuManager* manager_of(JSValueConst v) { return static_cast<MenuManager*>(JS_GetOpaque(v, g_menuManagerClass)); }
void manager_finalizer(JSRuntime*, JSValueConst val) { delete manager_of(val); }

MenuItem flags_item(uint32_t flags, int id, const std::string& text) {
    MenuItem m;
    m.text = text;
    m.id = id;
    m.separator = (flags & kMfSeparator) != 0;
    m.disabled = (flags & (kMfGrayed | kMfDisabled)) != 0;
    m.checked = (flags & kMfChecked) != 0;
    m.radio = (flags & kMfRadioCheck) != 0;
    return m;
}

Menu flatten(const MenuData& menu, int depth) {
    Menu out;
    for (const auto& e : menu.entries) {
        MenuItem m = e.item;
        if (const MenuPtr c = e.child()) {
            m.submenu = true;
            if (depth < kMenuDepth) m.children = flatten(*c, depth + 1);
        }
        out.push_back(std::move(m));
    }
    return out;
}

template <typename F>
void for_each_item(Menu& items, F&& f) {
    for (auto& m : items) {
        if (!m.separator && !m.submenu) f(m);
        for_each_item(m.children, f);
    }
}

template <typename F>
void for_each_item(MenuData& menu, F&& f, int depth = 0) {
    for (auto& e : menu.entries) {
        const MenuPtr c = e.child();
        if (!e.item.separator && !e.item.submenu && !c) f(e.item);
        for_each_item(e.item.children, f);
        if (c && depth < kMenuDepth) for_each_item(*c, f, depth + 1);
    }
}

MenuData* menu_or_throw(JSContext* ctx, JSValueConst self) {
    MenuPtr* m = menu_of(self);
    if (!m || !*m) JS_ThrowTypeError(ctx, "not a MenuObject");
    return m && *m ? m->get() : nullptr;
}

JSValue menu_AppendMenuItem(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuData* m = menu_or_throw(ctx, self);
    if (!m) return JS_EXCEPTION;
    const uint32_t flags = arg_u32(ctx, argc, argv, 0);
    if (flags & kMfPopup) return JS_ThrowTypeError(ctx, "AppendMenuItem: use AppendTo for submenus");
    m->entries.push_back({ flags_item(flags, arg_int(ctx, argc, argv, 1), arg_str(ctx, argc, argv, 2)), nullptr, {} });
    return JS_UNDEFINED;
}

JSValue menu_AppendMenuSeparator(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    MenuData* m = menu_or_throw(ctx, self);
    if (!m) return JS_EXCEPTION;
    m->entries.push_back({ flags_item(kMfSeparator, 0, {}), nullptr, {} });
    return JS_UNDEFINED;
}

bool menu_reaches(const MenuData& from, const MenuData* target, int depth = 0) {
    if (&from == target) return true;
    if (depth >= kMenuDepth) return false;
    for (const auto& e : from.entries)
        if (e.sub && menu_reaches(*e.sub, target, depth + 1)) return true;
    return false;
}

JSValue menu_AppendTo(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuPtr* m = menu_of(self);
    MenuPtr* parent = argc > 0 ? menu_of(argv[0]) : nullptr;
    if (!m || !*m || !parent || !*parent) return JS_ThrowTypeError(ctx, "AppendTo: argument 1 is not a MenuObject");
    MenuItem item = flags_item(arg_u32(ctx, argc, argv, 1), 0, arg_str(ctx, argc, argv, 2));
    item.submenu = true;
    if (menu_reaches(**m, parent->get())) (*parent)->entries.push_back({ item, nullptr, *m });
    else (*parent)->entries.push_back({ item, *m, {} });
    return JS_UNDEFINED;
}

JSValue menu_CheckMenuItem(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuData* m = menu_or_throw(ctx, self);
    if (!m) return JS_EXCEPTION;
    const int id = arg_int(ctx, argc, argv, 0);
    const bool on = arg_bool(ctx, argc, argv, 1);
    for_each_item(*m, [&](MenuItem& i) {
        if (i.id == id) i.checked = on;
    });
    return JS_UNDEFINED;
}

JSValue menu_CheckMenuRadioItem(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuData* m = menu_or_throw(ctx, self);
    if (!m) return JS_EXCEPTION;
    const int first = arg_int(ctx, argc, argv, 0), last = arg_int(ctx, argc, argv, 1), sel = arg_int(ctx, argc, argv, 2);
    for_each_item(*m, [&](MenuItem& i) {
        if (i.id < first || i.id > last) return;
        i.radio = true;
        i.checked = i.id == sel;
    });
    return JS_UNDEFINED;
}

JSValue menu_EnableMenuItem(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuData* m = menu_or_throw(ctx, self);
    if (!m) return JS_EXCEPTION;
    const int id = arg_int(ctx, argc, argv, 0);
    const bool on = arg_bool(ctx, argc, argv, 1, true);
    for_each_item(*m, [&](MenuItem& i) {
        if (i.id == id) i.disabled = !on;
    });
    return JS_UNDEFINED;
}

JSValue menu_TrackPopupMenu(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuData* m = menu_or_throw(ctx, self);
    if (!m) return JS_EXCEPTION;
    JsEngine::Impl* e = I(ctx);
    const Menu items = flatten(*m, 0);
    const int x = arg_int(ctx, argc, argv, 0), y = arg_int(ctx, argc, argv, 1);
    return JS_NewInt32(ctx, e->modal([&] { return e->host.popup_menu(x, y, items); }));
}

const JSCFunctionListEntry kMenuFuncs[] = {
    JS_CFUNC_DEF("AppendMenuItem", 3, menu_AppendMenuItem),
    JS_CFUNC_DEF("AppendMenuSeparator", 0, menu_AppendMenuSeparator),
    JS_CFUNC_DEF("AppendTo", 3, menu_AppendTo),
    JS_CFUNC_DEF("CheckMenuItem", 2, menu_CheckMenuItem),
    JS_CFUNC_DEF("CheckMenuRadioItem", 3, menu_CheckMenuRadioItem),
    JS_CFUNC_DEF("EnableMenuItem", 2, menu_EnableMenuItem),
    JS_CFUNC_DEF("TrackPopupMenu", 3, menu_TrackPopupMenu),
    JS_CFUNC_DEF("Dispose", 0, noop),
};

JSValue window_CreatePopupMenu(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JSValue obj = JS_NewObjectClass(ctx, (int)g_menuClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, new MenuPtr(std::make_shared<MenuData>()));
    return obj;
}

JSValue window_SetCursor(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_cursor(arg_int(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

template <bool Main>
JSValue fb_CreateMenuManager(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JSValue obj = JS_NewObjectClass(ctx, (int)g_menuManagerClass);
    if (!JS_IsException(obj)) JS_SetOpaque(obj, new MenuManager{ nullptr, Main });
    return obj;
}

JSValue manager_init(JSContext* ctx, JSValueConst self, MenuSourcePtr source, const char* what) {
    MenuManager* mm = manager_of(self);
    if (!mm) return JS_ThrowTypeError(ctx, "not a menu manager");
    mm->source = std::move(source);
    if (!mm->source) return throw_api_error(ctx, "%s: no menu", what);
    return JS_UNDEFINED;
}

JSValue manager_InitContext(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    Tracks tracks;
    if (argc > 0 && handle_of(argv[0])) tracks.push_back(*handle_of(argv[0]));
    else if (argc > 0 && list_of(argv[0])) tracks = *list_of(argv[0]);
    else return JS_ThrowTypeError(ctx, "argument 1 is not an FbMetadbHandle or FbMetadbHandleList");
    return manager_init(ctx, self, I(ctx)->host.context_menu(ContextKind::Tracks, tracks), "InitContext");
}

template <ContextKind K>
JSValue manager_InitKind(JSContext* ctx, JSValueConst self, int, JSValueConst*) {
    return manager_init(ctx, self, I(ctx)->host.context_menu(K, {}), K == ContextKind::Playlist ? "InitContextPlaylist" : "InitNowPlaying");
}

JSValue manager_Init(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    const std::string root = arg_str(ctx, argc, argv, 0);
    MenuSourcePtr src = I(ctx)->host.main_menu(root);
    if (!src) return JS_ThrowRangeError(ctx, "Init: unknown main menu '%s'", root.c_str());
    return manager_init(ctx, self, std::move(src), "Init");
}

JSValue manager_BuildMenu(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuManager* mm = manager_of(self);
    MenuPtr* m = argc > 0 ? menu_of(argv[0]) : nullptr;
    if (!m || !*m) return JS_ThrowTypeError(ctx, "BuildMenu: argument 1 is not a MenuObject");
    if (!mm || !mm->source) return throw_api_error(ctx, "BuildMenu: call %s first", mm && mm->main ? "Init" : "InitContext");
    const int base = arg_int(ctx, argc, argv, 1, 1);
    const int count = arg_int(ctx, argc, argv, 2, -1);
    const int maxId = count < 0 ? -1 : mm->main ? base + count - 1 : count;
    for (MenuItem& item : mm->source->build(base, maxId)) (*m)->entries.push_back({ std::move(item), nullptr, {} });
    return JS_UNDEFINED;
}

JSValue manager_ExecuteByID(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
    MenuManager* mm = manager_of(self);
    return JS_NewBool(ctx, mm && mm->source && mm->source->execute(arg_int(ctx, argc, argv, 0, -1)));
}

const JSCFunctionListEntry kMenuManagerFuncs[] = {
    JS_CFUNC_DEF("InitContext", 1, manager_InitContext),
    JS_CFUNC_DEF("InitContextPlaylist", 0, manager_InitKind<ContextKind::Playlist>),
    JS_CFUNC_DEF("InitNowPlaying", 0, manager_InitKind<ContextKind::NowPlaying>),
    JS_CFUNC_DEF("Init", 1, manager_Init),
    JS_CFUNC_DEF("BuildMenu", 3, manager_BuildMenu),
    JS_CFUNC_DEF("ExecuteByID", 1, manager_ExecuteByID),
    JS_CFUNC_DEF("Dispose", 0, noop),
};

template <std::string (JsHost::*Get)()>
JSValue fb_string(JSContext* ctx, JSValueConst) { return new_string(ctx, (I(ctx)->host.*Get)()); }

JSValue fb_Volume(JSContext* ctx, JSValueConst) { return JS_NewFloat64(ctx, I(ctx)->host.volume()); }
JSValue fb_SetVolume(JSContext* ctx, JSValueConst, JSValueConst v) {
    double d = 0;
    if (JS_ToFloat64(ctx, &d, v) == 0 && std::isfinite(d)) I(ctx)->host.set_volume(std::clamp(d, -100.0, 0.0));
    return JS_UNDEFINED;
}

template <int Step>
JSValue fb_VolumeStep(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JsHost& h = I(ctx)->host;
    h.set_volume(Step == 0 ? (h.volume() > -100 ? -100.0 : 0.0) : std::clamp(h.volume() + Step, -100.0, 0.0));
    return JS_UNDEFINED;
}

template <Flag F>
JSValue fb_GetFlag(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.flag(F)); }
template <Flag F>
JSValue fb_SetFlag(JSContext* ctx, JSValueConst, JSValueConst v) {
    I(ctx)->host.set_flag(F, JS_ToBool(ctx, v) > 0);
    return JS_UNDEFINED;
}

JSValue fb_RunMainMenuCommand(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.run_main_menu_command(arg_str(ctx, argc, argv, 0)));
}

JSValue fb_IsMainMenuCommandChecked(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.main_menu_command_checked(arg_str(ctx, argc, argv, 0)));
}

JSValue fb_RunContextCommand(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.run_context_command(arg_str(ctx, argc, argv, 0), nullptr));
}

JSValue fb_RunContextCommandWithMetadb(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Tracks tracks;
    if (argc > 1 && handle_of(argv[1])) tracks.push_back(*handle_of(argv[1]));
    else if (argc > 1 && list_of(argv[1])) tracks = *list_of(argv[1]);
    else return JS_ThrowTypeError(ctx, "argument 2 is not an FbMetadbHandle or FbMetadbHandleList");
    return JS_NewBool(ctx, I(ctx)->host.run_context_command(arg_str(ctx, argc, argv, 0), &tracks));
}

JSValue fb_ShowPopupMessage(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.popup_message(arg_str(ctx, argc, argv, 0), argc > 1 ? arg_str(ctx, argc, argv, 1) : std::string("JS Panel"));
    return JS_UNDEFINED;
}

JSValue fb_RegisterMainMenuCommand(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 2) return JS_ThrowTypeError(ctx, "RegisterMainMenuCommand: id and name expected");
    std::string name = arg_str(ctx, argc, argv, 1);
    if (name.empty()) return JS_ThrowTypeError(ctx, "RegisterMainMenuCommand: empty name");
    I(ctx)->menuCommands[arg_int(ctx, argc, argv, 0)] = { std::move(name), argc > 2 ? arg_str(ctx, argc, argv, 2) : std::string() };
    return JS_UNDEFINED;
}

JSValue fb_UnregisterMainMenuCommand(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->menuCommands.erase(arg_int(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

JSValue fb_GetFocusItem(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_handle(ctx, I(ctx)->host.focus_item()); }

JSValue fb_GetQueryItems(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Tracks* l = arg_tracks(ctx, argc, argv, 0);
    if (!l) return JS_EXCEPTION;
    std::string err;
    Tracks out = I(ctx)->host.query_items(*l, arg_str(ctx, argc, argv, 1), err);
    if (!err.empty()) return JS_ThrowSyntaxError(ctx, "GetQueryItems: %s", err.c_str());
    return new_list(ctx, std::move(out));
}

JSValue fb_IsMetadbInMediaLibrary(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    return JS_NewBool(ctx, I(ctx)->host.in_library(t));
}

JSValue fb_IsLibraryEnabled(JSContext* ctx, JSValueConst, int, JSValueConst*) { return JS_NewBool(ctx, I(ctx)->host.library_enabled()); }

JSValue fb_GetLibraryRelativePath(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    return new_string(ctx, I(ctx)->host.library_relative_path(t));
}

JSValue fb_Exit(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    I(ctx)->host.exit_app();
    return JS_UNDEFINED;
}

std::string to_json(JSContext* ctx, JSValueConst v);

JSValue json_of(JSContext* ctx, JSValue v) {
    const std::string s = to_json(ctx, v);
    JS_FreeValue(ctx, v);
    return new_string(ctx, s);
}

JSValue fb_ReplaygainMode(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->host.replaygain_mode()); }
JSValue fb_SetReplaygainMode(JSContext* ctx, JSValueConst, JSValueConst v) {
    int32_t m = -1;
    if (JS_ToInt32(ctx, &m, v) != 0) return JS_EXCEPTION;
    if (m < 0 || m > 3) return JS_ThrowRangeError(ctx, "ReplaygainMode: %d is not 0-3", m);
    I(ctx)->host.set_replaygain_mode(m);
    return JS_UNDEFINED;
}

JSValue fb_GetOutputDevices(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JSValue arr = JS_NewArray(ctx);
    uint32_t i = 0;
    for (const OutputDevice& d : I(ctx)->host.output_devices()) {
        JSValue o = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, o, "active", JS_NewBool(ctx, d.active));
        set_str(ctx, o, "device_id", d.device);
        set_str(ctx, o, "name", d.name);
        set_str(ctx, o, "output_id", d.output);
        JS_SetPropertyUint32(ctx, arr, i++, o);
    }
    return json_of(ctx, arr);
}

JSValue fb_SetOutputDevice(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_output_device(arg_str(ctx, argc, argv, 0), arg_str(ctx, argc, argv, 1));
    return JS_UNDEFINED;
}

JSValue fb_GetDSPPresets(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    int selected = -1;
    const std::vector<std::string> names = I(ctx)->host.dsp_presets(selected);
    JSValue arr = JS_NewArray(ctx);
    for (uint32_t i = 0; i < names.size(); ++i) {
        JSValue o = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, o, "active", JS_NewBool(ctx, (int)i == selected));
        set_str(ctx, o, "name", names[i]);
        JS_SetPropertyUint32(ctx, arr, i, o);
    }
    return json_of(ctx, arr);
}

JSValue fb_SetDSPPreset(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const int idx = arg_int(ctx, argc, argv, 0, -1);
    if (!I(ctx)->host.set_dsp_preset(idx)) return JS_ThrowRangeError(ctx, "SetDSPPreset: no preset %d", idx);
    return JS_UNDEFINED;
}

JSValue fb_DoDragDrop(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Tracks* l = arg_tracks(ctx, argc, argv, 1);
    if (!l) return JS_EXCEPTION;
    if (l->empty()) return JS_NewInt32(ctx, 0);
    const int effects = arg_int(ctx, argc, argv, 2, 1);
    JsEngine::Impl* e = I(ctx);
    const Tracks tracks = *l;
    return JS_NewInt32(ctx, e->modal([&] { return e->host.drag_tracks(tracks, effects); }));
}

JSValue fb_CopyHandleListToClipboard(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Tracks* l = arg_tracks(ctx, argc, argv, 0);
    if (!l) return JS_EXCEPTION;
    return JS_NewBool(ctx, !l->empty() && I(ctx)->host.copy_tracks(*l));
}

JSValue fb_CheckClipboardContents(JSContext* ctx, JSValueConst, int, JSValueConst*) { return JS_NewBool(ctx, I(ctx)->host.clipboard_has_tracks()); }

JSValue fb_GetClipboardContents(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_list(ctx, I(ctx)->host.clipboard_tracks()); }

JSValue fb_ShowLibrarySearchUI(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.library_search(arg_str(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

const JSCFunctionListEntry kFbFuncs[] = {
    JS_CFUNC_DEF("TitleFormat", 1, fb_TitleFormat),
    JS_CFUNC_DEF("Play", 0, fb_playback<Playback::Play>),
    JS_CFUNC_DEF("Pause", 0, fb_playback<Playback::Pause>),
    JS_CFUNC_DEF("PlayOrPause", 0, fb_playback<Playback::PlayOrPause>),
    JS_CFUNC_DEF("Stop", 0, fb_playback<Playback::Stop>),
    JS_CFUNC_DEF("Next", 0, fb_playback<Playback::Next>),
    JS_CFUNC_DEF("Prev", 0, fb_playback<Playback::Prev>),
    JS_CFUNC_DEF("trace", 1, console_log),
    JS_CFUNC_DEF("GetNowPlaying", 0, fb_GetNowPlaying),
    JS_CFUNC_DEF("GetLibraryItems", 0, fb_GetLibraryItems),
    JS_CFUNC_DEF("CreateHandleList", 0, fb_CreateHandleList),
    JS_CGETSET_DEF("IsPlaying", fb_IsPlaying, nullptr),
    JS_CGETSET_DEF("IsPaused", fb_IsPaused, nullptr),
    JS_CGETSET_DEF("PlaybackTime", fb_PlaybackTime, fb_SetPlaybackTime),
    JS_CGETSET_DEF("PlaybackLength", fb_PlaybackLength, nullptr),
    JS_CFUNC_DEF("Random", 0, fb_playback<Playback::Random>),
    JS_CGETSET_DEF("ProfilePath", fb_string<&JsHost::profile_path>, nullptr),
    JS_CGETSET_DEF("ComponentPath", fb_string<&JsHost::component_path>, nullptr),
    JS_CGETSET_DEF("FoobarPath", fb_string<&JsHost::foobar_path>, nullptr),
    JS_CGETSET_DEF("Version", fb_string<&JsHost::version>, nullptr),
    JS_CGETSET_DEF("Volume", fb_Volume, fb_SetVolume),
    JS_CFUNC_DEF("VolumeUp", 0, fb_VolumeStep<2>),
    JS_CFUNC_DEF("VolumeDown", 0, fb_VolumeStep<-2>),
    JS_CFUNC_DEF("VolumeMute", 0, fb_VolumeStep<0>),
    JS_CGETSET_DEF("StopAfterCurrent", fb_GetFlag<Flag::StopAfterCurrent>, fb_SetFlag<Flag::StopAfterCurrent>),
    JS_CGETSET_DEF("CursorFollowPlayback", fb_GetFlag<Flag::CursorFollowPlayback>, fb_SetFlag<Flag::CursorFollowPlayback>),
    JS_CGETSET_DEF("PlaybackFollowCursor", fb_GetFlag<Flag::PlaybackFollowCursor>, fb_SetFlag<Flag::PlaybackFollowCursor>),
    JS_CGETSET_DEF("AlwaysOnTop", fb_GetFlag<Flag::AlwaysOnTop>, fb_SetFlag<Flag::AlwaysOnTop>),
    JS_CGETSET_DEF("ReplaygainMode", fb_ReplaygainMode, fb_SetReplaygainMode),
    JS_CFUNC_DEF("GetOutputDevices", 0, fb_GetOutputDevices),
    JS_CFUNC_DEF("SetOutputDevice", 2, fb_SetOutputDevice),
    JS_CFUNC_DEF("GetDSPPresets", 0, fb_GetDSPPresets),
    JS_CFUNC_DEF("SetDSPPreset", 1, fb_SetDSPPreset),
    JS_CFUNC_DEF("ShowLibrarySearchUI", 1, fb_ShowLibrarySearchUI),
    JS_CFUNC_DEF("DoDragDrop", 4, fb_DoDragDrop),
    JS_CFUNC_DEF("CopyHandleListToClipboard", 1, fb_CopyHandleListToClipboard),
    JS_CFUNC_DEF("CheckClipboardContents", 0, fb_CheckClipboardContents),
    JS_CFUNC_DEF("GetClipboardContents", 1, fb_GetClipboardContents),
    JS_CFUNC_DEF("RunMainMenuCommand", 1, fb_RunMainMenuCommand),
    JS_CFUNC_DEF("IsMainMenuCommandChecked", 1, fb_IsMainMenuCommandChecked),
    JS_CFUNC_DEF("RunContextCommand", 1, fb_RunContextCommand),
    JS_CFUNC_DEF("RunContextCommandWithMetadb", 2, fb_RunContextCommandWithMetadb),
    JS_CFUNC_DEF("ShowPopupMessage", 2, fb_ShowPopupMessage),
    JS_CFUNC_DEF("GetFocusItem", 0, fb_GetFocusItem),
    JS_CFUNC_DEF("RegisterMainMenuCommand", 3, fb_RegisterMainMenuCommand),
    JS_CFUNC_DEF("UnregisterMainMenuCommand", 1, fb_UnregisterMainMenuCommand),
    JS_CFUNC_DEF("GetQueryItems", 2, fb_GetQueryItems),
    JS_CFUNC_DEF("IsMetadbInMediaLibrary", 1, fb_IsMetadbInMediaLibrary),
    JS_CFUNC_DEF("IsLibraryEnabled", 0, fb_IsLibraryEnabled),
    JS_CFUNC_DEF("GetLibraryRelativePath", 1, fb_GetLibraryRelativePath),
    JS_CFUNC_DEF("Exit", 0, fb_Exit),
    JS_CFUNC_DEF("CreateContextMenuManager", 0, fb_CreateMenuManager<false>),
    JS_CFUNC_DEF("CreateMainMenuManager", 0, fb_CreateMenuManager<true>),
};

JSValue album_object(JSContext* ctx, const LibraryAlbum& a) {
    JSValue o = JS_NewObject(ctx);
    set_str(ctx, o, "Id", a.id);
    set_str(ctx, o, "Name", a.name);
    set_str(ctx, o, "Artist", a.artist);
    set_str(ctx, o, "ArtistId", a.artistId);
    set_str(ctx, o, "CoverArtId", a.coverArtId);
    set_str(ctx, o, "Created", a.created);
    set_int(ctx, o, "Year", a.year);
    set_int(ctx, o, "SongCount", a.songCount);
    return o;
}

JSValue artist_object(JSContext* ctx, const LibraryArtist& a) {
    JSValue o = JS_NewObject(ctx);
    set_str(ctx, o, "Id", a.id);
    set_str(ctx, o, "Name", a.name);
    set_str(ctx, o, "CoverArtId", a.coverArtId);
    set_int(ctx, o, "AlbumCount", a.albumCount);
    set_int(ctx, o, "SongCount", a.songCount);
    return o;
}

JSValue nd_IsAvailable(JSContext* ctx, JSValueConst) {
    return JS_NewBool(ctx, I(ctx)->host.navidrome_state() != LibraryState::Missing);
}

JSValue nd_IsConfigured(JSContext* ctx, JSValueConst) {
    return JS_NewBool(ctx, I(ctx)->host.navidrome_state() == LibraryState::Ready);
}

JSValue nd_GetAlbumsAsync(JSContext* ctx, JSValueConst, int, JSValueConst*) { return I(ctx)->request_albums(false); }
JSValue nd_GetArtistsAsync(JSContext* ctx, JSValueConst, int, JSValueConst*) { return I(ctx)->request_albums(true); }

void reject_with(JsEngine::Impl* e, int id, const std::string& message) {
    JSValue error = JS_NewError(e->ctx);
    set_str(e->ctx, error, "message", message);
    e->settle_promise(id, error, false);
}

JSValue nd_SearchAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.navidrome_search(arg_str(ctx, argc, argv, 0), [token, e, id](SearchResult r, std::string err) {
        if (!*token) return;
        if (!err.empty()) return reject_with(e, id, err);
        JSContext* c = e->ctx;
        JSValue o = JS_NewObject(c), artists = JS_NewArray(c), albums = JS_NewArray(c);
        for (uint32_t i = 0; i < r.artists.size(); ++i) JS_SetPropertyUint32(c, artists, i, artist_object(c, r.artists[i]));
        for (uint32_t i = 0; i < r.albums.size(); ++i) JS_SetPropertyUint32(c, albums, i, album_object(c, r.albums[i]));
        JS_SetPropertyStr(c, o, "Artists", artists);
        JS_SetPropertyStr(c, o, "Albums", albums);
        JS_SetPropertyStr(c, o, "Tracks", new_list(c, std::move(r.tracks)));
        e->settle_promise(id, o);
    });
    return promise;
}

JSValue nd_GetArtistInfoAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.navidrome_artist_info(arg_str(ctx, argc, argv, 0), [token, e, id](ArtistInfo info, std::string err) {
        if (!*token) return;
        if (!err.empty()) return reject_with(e, id, err);
        JSContext* c = e->ctx;
        JSValue o = JS_NewObject(c);
        set_str(c, o, "Id", info.id);
        set_str(c, o, "Biography", info.biography);
        set_str(c, o, "ImageUrl", info.imageUrl);
        set_str(c, o, "LastFmUrl", info.lastFmUrl);
        e->settle_promise(id, o);
    });
    return promise;
}

JSValue nd_GetLyricsAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.navidrome_lyrics(t, [token, e, id](LyricsResult r, std::string err) {
        if (!*token) return;
        if (!err.empty()) return reject_with(e, id, err);
        JSContext* c = e->ctx;
        if (!r.found) return e->settle_promise(id, JS_NULL);
        JSValue o = JS_NewObject(c), lines = JS_NewArray(c);
        JS_SetPropertyStr(c, o, "Synced", JS_NewBool(c, r.synced));
        for (uint32_t i = 0; i < r.lines.size(); ++i) {
            JSValue line = JS_NewObject(c);
            set_int(c, line, "Time", r.lines[i].first);
            set_str(c, line, "Text", r.lines[i].second);
            JS_SetPropertyUint32(c, lines, i, line);
        }
        JS_SetPropertyStr(c, o, "Lines", lines);
        e->settle_promise(id, o);
    });
    return promise;
}

JSValue float32_array(JSContext* ctx, const std::vector<float>& v) {
    JSValue buffer = JS_NewArrayBufferCopy(ctx, reinterpret_cast<const uint8_t*>(v.data()), v.size() * sizeof(float));
    if (JS_IsException(buffer)) return buffer;
    JSValue array = JS_NewTypedArray(ctx, 1, &buffer, JS_TYPED_ARRAY_FLOAT32);
    JS_FreeValue(ctx, buffer);
    return array;
}

template <bool V2>
JSValue waveform_value(JSContext* ctx, const Waveform& w) {
    if (!V2) return float32_array(ctx, w.average);
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "peaks", float32_array(ctx, w.peaks));
    JS_SetPropertyStr(ctx, o, "rms", float32_array(ctx, w.rms));
    return o;
}

template <bool V2>
JSValue utils_GetWaveformAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const char* name = V2 ? "GetWaveformAsyncV2" : "GetWaveformAsync";
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    WaveformRequest req;
    const auto given = [&](int i) { return argc > i && !JS_IsUndefined(argv[i]); };
    if (given(1)) {
        double points = 0;
        if (JS_ToFloat64(ctx, &points, argv[1])) return JS_EXCEPTION;
        if (!(points >= 1 && points <= 65536)) return JS_ThrowRangeError(ctx, "%s: points must be 1 to 65536", name);
        req.points = (int)points;
    }
    for (int i : { 2, 3 }) {
        if (!given(i)) continue;
        double v = 0;
        if (JS_ToFloat64(ctx, &v, argv[i])) return JS_EXCEPTION;
        if (!std::isfinite(v) || v < 0) return JS_ThrowRangeError(ctx, "%s: %s must be a finite number of seconds, 0 or more", name, i == 2 ? "start" : "duration");
        (i == 2 ? req.start : req.duration) = v;
    }
    const bool hasProgress = given(4) && !JS_IsNull(argv[4]);
    if (hasProgress && !JS_IsFunction(ctx, argv[4])) return JS_ThrowTypeError(ctx, "%s: on_progress must be a function, null or undefined", name);
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    WaveformProgress progress;
    if (hasProgress) {
        e->progressFns[id] = JS_DupValue(ctx, argv[4]);
        progress = [token, e, id](const Waveform& part, int from) {
            if (!*token || !e->error.empty()) return false;
            auto it = e->progressFns.find(id);
            if (it == e->progressFns.end()) return false;
            JSContext* c = e->ctx;
            JSValue fn = JS_DupValue(c, it->second);
            JSValue args[2] = { waveform_value<V2>(c, part), JS_NewInt32(c, from) };
            JSValue r;
            {
                JsEngine::Impl::Budget b(*e);
                r = JS_Call(c, fn, JS_UNDEFINED, 2, args);
            }
            bool keep = true;
            if (JS_IsException(r)) {
                e->report_exception();
                keep = false;
            } else {
                keep = !(JS_IsBool(r) && !JS_ToBool(c, r));
                JS_FreeValue(c, r);
            }
            for (JSValue& v : args) JS_FreeValue(c, v);
            JS_FreeValue(c, fn);
            e->drain_jobs();
            return keep;
        };
    }
    e->host.waveform(t, req, std::move(progress), [token, e, id](Waveform w, std::string err) {
        if (!*token) return;
        auto it = e->progressFns.find(id);
        if (it != e->progressFns.end()) {
            JS_FreeValue(e->ctx, it->second);
            e->progressFns.erase(it);
        }
        if (!err.empty()) return reject_with(e, id, err);
        e->settle_promise(id, waveform_value<V2>(e->ctx, w));
    });
    return promise;
}

template <bool Artist, bool Add>
JSValue nd_play(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string id = arg_str(ctx, argc, argv, 0);
    if (id.empty()) return JS_ThrowTypeError(ctx, "the first argument must be an id");
    bool replace = !Add, play = !Add;
    if (!Add && argc > 1) replace = JS_ToBool(ctx, argv[1]) > 0;
    if (!Add && argc > 2) play = JS_ToBool(ctx, argv[2]) > 0;
    I(ctx)->host.navidrome_play(Artist, id, replace, play);
    return JS_UNDEFINED;
}

const JSCFunctionListEntry kNavidromeFuncs[] = {
    JS_CGETSET_DEF("IsAvailable", nd_IsAvailable, nullptr),
    JS_CGETSET_DEF("IsConfigured", nd_IsConfigured, nullptr),
    JS_CFUNC_DEF("GetAlbumsAsync", 0, nd_GetAlbumsAsync),
    JS_CFUNC_DEF("GetArtistsAsync", 0, nd_GetArtistsAsync),
    JS_CFUNC_DEF("GetArtistInfoAsync", 1, nd_GetArtistInfoAsync),
    JS_CFUNC_DEF("SearchAsync", 1, nd_SearchAsync),
    JS_CFUNC_DEF("GetLyricsAsync", 1, nd_GetLyricsAsync),
    JS_CFUNC_DEF("PlayAlbum", 3, (nd_play<false, false>)),
    JS_CFUNC_DEF("AddAlbum", 1, (nd_play<false, true>)),
    JS_CFUNC_DEF("PlayArtist", 3, (nd_play<true, false>)),
    JS_CFUNC_DEF("AddArtist", 1, (nd_play<true, true>)),
};

ImageCache<pui::gfx::ImagePtr>& image_cache() {
    static ImageCache<pui::gfx::ImagePtr> cache(64u * 1024 * 1024, 256);
    return cache;
}

JSValue gdi_Image(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string path = script_relative(e, arg_str(ctx, argc, argv, 0));
    const std::string stamp = file_stamp(path);
    if (stamp.empty()) return new_bitmap(ctx, e->host.load_image(path), path);
    const std::string key = path + "|" + stamp;
    pui::gfx::ImagePtr img;
    if (!image_cache().get(key, img)) {
        img = e->host.load_image(path);
        if (img) {
            const std::size_t bytes = (std::size_t)img->width() * (std::size_t)img->height() * 4u;
            if (bytes <= 16u * 1024 * 1024) image_cache().put(key, img, bytes);
        }
    }
    return new_bitmap(ctx, img, path);
}

JSValue gdi_CreateImage(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const int w = arg_int(ctx, argc, argv, 0), h = arg_int(ctx, argc, argv, 1);
    if (w <= 0 || h <= 0 || (long long)w * h > 64LL * 1024 * 1024) return JS_ThrowRangeError(ctx, "CreateImage: invalid size %dx%d", w, h);
    return new_bitmap(ctx, img::blank(w, h));
}

JSValue gdi_LoadImageAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string given = arg_str(ctx, argc, argv, 1);
    const int task = e->nextTask++;
    std::shared_ptr<bool> token = e->alive;
    e->host.load_image_async(script_relative(e, given), [token, e, task, given](pui::gfx::ImagePtr img, std::string) {
        if (*token) e->image_loaded(task, std::move(img), given);
    });
    return JS_NewInt32(ctx, task);
}

JSValue gdi_LoadImageAsyncV2(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.load_image_async(script_relative(e, arg_str(ctx, argc, argv, 1)), [token, e, id](pui::gfx::ImagePtr img, std::string) {
        if (*token) e->settle_promise(id, new_bitmap(e->ctx, img));
    });
    return promise;
}

const JSCFunctionListEntry kGdiFuncs[] = {
    JS_CFUNC_DEF("Font", 3, gdi_Font),
    JS_CFUNC_DEF("Image", 1, gdi_Image),
    JS_CFUNC_DEF("CreateImage", 2, gdi_CreateImage),
    JS_CFUNC_DEF("LoadImageAsync", 2, gdi_LoadImageAsync),
    JS_CFUNC_DEF("LoadImageAsyncV2", 2, gdi_LoadImageAsyncV2),
};

JSValue utils_GetAlbumArtAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 1);
    if (!t) return JS_EXCEPTION;
    const int artId = arg_int(ctx, argc, argv, 2, 0);
    JsEngine::Impl* self = I(ctx);
    std::shared_ptr<bool> token = self->alive;
    self->host.album_art(t, artId, [token, self, t, artId](pui::gfx::ImagePtr img, std::string path) {
        if (*token) self->art_done(t, artId, std::move(img), path);
    });
    return JS_UNDEFINED;
}

JSValue utils_IsKeyPressed(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.key_pressed(arg_int(ctx, argc, argv, 0)));
}

JSValue utils_CheckComponent(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.has_component(arg_str(ctx, argc, argv, 0), arg_bool(ctx, argc, argv, 1, true)));
}

JSValue utils_CheckFont(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string name = arg_str(ctx, argc, argv, 0);
    if (name.empty()) return JS_FALSE;
    pui::gfx::Pixels px;
    px.w = px.h = 1;
    px.pargb.assign(1, 0);
    auto canvas = I(ctx)->host.pixels_canvas(px, 1.0);
    if (!canvas) return JS_TRUE;
    return JS_NewBool(ctx, canvas->set_font(font_spec(name, 12, 0)));
}

JSValue split_path(JSContext* ctx, const std::string& in) {
    const std::string path = fix_path(in);
    const auto cut = path.find_last_of("/\\");
    const std::string dir = cut == std::string::npos ? std::string() : path.substr(0, cut + 1);
    const std::string file = cut == std::string::npos ? path : path.substr(cut + 1);
    const auto dot = file.find_last_of('.');
    JSValue arr = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, arr, 0, new_string(ctx, dir));
    JS_SetPropertyUint32(ctx, arr, 1, new_string(ctx, dot == std::string::npos || dot == 0 ? file : file.substr(0, dot)));
    JS_SetPropertyUint32(ctx, arr, 2, new_string(ctx, dot == std::string::npos || dot == 0 ? std::string() : file.substr(dot)));
    return arr;
}

JSValue utils_SplitFilePath(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return split_path(ctx, arg_str(ctx, argc, argv, 0)); }

enum class FileQuery { Exists, File, Directory, Size };

JSValue file_query(JSContext* ctx, const std::string& path, FileQuery q) {
    std::error_code ec;
    const auto p = fs_path(fix_path(path));
    switch (q) {
    case FileQuery::Exists: return JS_NewBool(ctx, std::filesystem::exists(p, ec));
    case FileQuery::File: return JS_NewBool(ctx, std::filesystem::is_regular_file(p, ec));
    case FileQuery::Directory: return JS_NewBool(ctx, std::filesystem::is_directory(p, ec));
    case FileQuery::Size: {
        const auto n = std::filesystem::file_size(p, ec);
        return JS_NewFloat64(ctx, ec ? 0.0 : (double)n);
    }
    }
    return JS_UNDEFINED;
}

template <FileQuery Q>
JSValue utils_file(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return file_query(ctx, arg_str(ctx, argc, argv, 0), Q); }

JSValue utils_FileTest(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string path = arg_str(ctx, argc, argv, 0), mode = arg_str(ctx, argc, argv, 1);
    if (mode == "e") return file_query(ctx, path, FileQuery::Exists);
    if (mode == "s") return file_query(ctx, path, FileQuery::Size);
    if (mode == "d") return file_query(ctx, path, FileQuery::Directory);
    if (mode == "split") return split_path(ctx, path);
    if (mode == "chardet") return JS_NewInt32(ctx, 65001);
    return JS_ThrowRangeError(ctx, "FileTest: unknown mode '%s'", mode.c_str());
}

JSValue utils_ReadTextFile(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::string out;
    if (!I(ctx)->host.read_text_file(fix_path(arg_str(ctx, argc, argv, 0)), out)) return JS_NewString(ctx, "");
    return new_string(ctx, out);
}

JSValue utils_WriteTextFile(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 0)) return JS_FALSE;
    return JS_NewBool(ctx, I(ctx)->host.write_text_file(fix_path(arg_str(ctx, argc, argv, 0)), arg_str(ctx, argc, argv, 1)));
}

std::string trim(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t\r"), e = s.find_last_not_of(" \t\r");
    return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}

bool same_ci(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower((unsigned char)x) == std::tolower((unsigned char)y); });
}

struct IniLine {
    std::string section, key;
    size_t value = std::string::npos;
};

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) nl = text.size();
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    return lines;
}

IniLine parse_ini_line(const std::string& raw, const std::string& section) {
    const std::string line = trim(raw);
    IniLine out{ section, {} };
    if (line.size() >= 2 && line.front() == '[' && line.back() == ']') out.section = trim(line.substr(1, line.size() - 2));
    else if (!line.empty() && line[0] != ';' && line.find('=') != std::string::npos) {
        out.key = trim(line.substr(0, line.find('=')));
        out.value = raw.find('=') + 1;
    }
    return out;
}

std::string ini_read(const std::string& text, const std::string& section, const std::string& key, const std::string& def) {
    std::string current;
    for (const auto& raw : split_lines(text)) {
        const IniLine l = parse_ini_line(raw, current);
        current = l.section;
        if (l.value == std::string::npos || !same_ci(current, section) || !same_ci(l.key, key)) continue;
        std::string v = trim(raw.substr(l.value));
        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front()) v = v.substr(1, v.size() - 2);
        return v;
    }
    return def;
}

std::string ini_write(const std::string& text, const std::string& section, const std::string& key, const std::string& value) {
    const std::string eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    auto lines = split_lines(text);
    for (auto& l : lines)
        if (!l.empty() && l.back() == '\r') l.pop_back();
    std::string current;
    size_t insert = std::string::npos;
    bool replaced = false;
    for (size_t i = 0; i < lines.size() && !replaced; ++i) {
        const IniLine l = parse_ini_line(lines[i], current);
        current = l.section;
        if (!same_ci(current, section)) continue;
        if (l.value != std::string::npos && same_ci(l.key, key)) {
            lines[i] = l.key + "=" + value;
            replaced = true;
        } else if (!trim(lines[i]).empty()) insert = i + 1;
    }
    if (!replaced && insert != std::string::npos) lines.insert(lines.begin() + (std::ptrdiff_t)insert, key + "=" + value);
    else if (!replaced) {
        if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back("");
        lines.push_back("[" + section + "]");
        lines.push_back(key + "=" + value);
    }
    std::string out;
    for (const auto& l : lines) out += l + eol;
    return out;
}

JSValue utils_ReadINI(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::string text;
    I(ctx)->host.read_text_file(fix_path(arg_str(ctx, argc, argv, 0)), text);
    return new_string(ctx, ini_read(text, arg_str(ctx, argc, argv, 1), arg_str(ctx, argc, argv, 2), arg_str(ctx, argc, argv, 3)));
}

JSValue utils_WriteINI(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 0)) return JS_FALSE;
    const std::string path = fix_path(arg_str(ctx, argc, argv, 0)), section = arg_str(ctx, argc, argv, 1), key = arg_str(ctx, argc, argv, 2);
    if (section.empty() || key.empty()) return JS_FALSE;
    std::string text;
    I(ctx)->host.read_text_file(path, text);
    return JS_NewBool(ctx, I(ctx)->host.write_text_file(path, ini_write(text, section, key, arg_str(ctx, argc, argv, 3))));
}

bool wildcard(const char* p, const char* s) {
    for (; *p; ++p, ++s) {
        if (*p == '*') {
            for (const char* t = s;; ++t) {
                if (wildcard(p + 1, t)) return true;
                if (!*t) return false;
            }
        }
        if (!*s || (*p != '?' && std::tolower((unsigned char)*p) != std::tolower((unsigned char)*s))) return false;
    }
    return !*s;
}

JSValue utils_Glob(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    constexpr uint32_t kDirectory = 0x10;
    const std::string pattern = fix_path(arg_str(ctx, argc, argv, 0));
    const uint32_t exclude = arg_u32(ctx, argc, argv, 1, kDirectory), include = arg_u32(ctx, argc, argv, 2, 0xffffffffu);
    const auto cut = pattern.find_last_of("/\\");
    const std::string dir = cut == std::string::npos ? std::string() : pattern.substr(0, cut + 1);
    const std::string mask = cut == std::string::npos ? pattern : pattern.substr(cut + 1);
    std::vector<std::string> names;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(fs_path(dir.empty() ? std::string(".") : dir), ec), end; !ec && it != end; it.increment(ec)) {
        const bool isDir = it->is_directory(ec);
        const uint32_t attr = isDir ? kDirectory : 0x80;
        if ((attr & exclude) || !(attr & include)) continue;
        const std::string name = fs_utf8(it->path().filename());
        if (wildcard(mask.c_str(), name.c_str())) names.push_back(dir + name);
    }
    std::sort(names.begin(), names.end());
    JSValue arr = JS_NewArray(ctx);
    for (uint32_t i = 0; i < names.size(); ++i) JS_SetPropertyUint32(ctx, arr, i, new_string(ctx, names[i]));
    return arr;
}

JSValue utils_FormatDuration(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    long long t = (long long)std::max(0.0, std::floor(arg_num(ctx, argc, argv, 0)));
    const long long w = t / 604800, d = t / 86400 % 7, h = t / 3600 % 24, m = t / 60 % 60, sec = t % 60;
    char buf[64];
    std::string out;
    if (w) out += std::to_string(w) + "wk ";
    if (w || d) out += std::to_string(d) + "d ";
    if (w || d || h) snprintf(buf, sizeof buf, "%lld:%02lld:%02lld", h, m, sec);
    else snprintf(buf, sizeof buf, "%lld:%02lld", m, sec);
    return new_string(ctx, out + buf);
}

JSValue utils_FormatFileSize(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    double n = std::max(0.0, arg_num(ctx, argc, argv, 0));
    static const char* const units[] = { "B", "KB", "MB", "GB", "TB" };
    int u = 0;
    while (n >= 1024 && u < 4) {
        n /= 1024;
        ++u;
    }
    char buf[64];
    if (u == 0) snprintf(buf, sizeof buf, "%.0f B", n);
    else snprintf(buf, sizeof buf, "%.2f %s", n, units[u]);
    return new_string(ctx, buf);
}

JSValue utils_InputBox(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string prompt = arg_str(ctx, argc, argv, 1), caption = arg_str(ctx, argc, argv, 2);
    const std::string def = arg_str(ctx, argc, argv, 3);
    std::string value = def;
    const bool ok = e->modal([&] { return e->host.input_box(prompt, caption, value); });
    if (ok) return new_string(ctx, value);
    if (arg_bool(ctx, argc, argv, 4)) return throw_api_error(ctx, "Dialog window was closed");
    return new_string(ctx, def);
}

JSValue utils_GetSystemMetrics(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.system_metric(arg_int(ctx, argc, argv, 0)));
}

JSValue utils_GetAlbumArtV2(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    std::string path;
    auto img = I(ctx)->host.album_art_sync(t, arg_int(ctx, argc, argv, 1, 0), path);
    return new_bitmap(ctx, img, path);
}

JSValue utils_GetAlbumArtAsyncV2(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 1);
    if (!t) return JS_EXCEPTION;
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.album_art(t, arg_int(ctx, argc, argv, 2, 0), [token, e, id](pui::gfx::ImagePtr img, std::string path) {
        if (!*token) return;
        JSValue o = JS_NewObject(e->ctx);
        JS_SetPropertyStr(e->ctx, o, "image", new_bitmap(e->ctx, img, path));
        set_str(e->ctx, o, "path", path);
        e->settle_promise(id, o);
    });
    return promise;
}

JSValue utils_GetSysColour(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    uint32_t argb = 0;
    return JS_NewUint32(ctx, I(ctx)->host.sys_colour(arg_int(ctx, argc, argv, 0, -1), argb) ? argb : 0);
}

JSValue utils_ColourPicker(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    uint32_t argb = arg_u32(ctx, argc, argv, 1, 0xff000000u);
    e->modal([&] { return e->host.pick_colour(argb); });
    return JS_NewUint32(ctx, argb);
}

JSValue utils_DetectCharset(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string path = fix_path(arg_str(ctx, argc, argv, 0));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(fs_path(path), ec)) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, detect_codepage(read_file(path)));
}

JSValue utils_LoadFont(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string path = script_relative(e, arg_str(ctx, argc, argv, 0));
    const std::vector<std::string> names = font_families(read_file(path));
    if (names.empty() || !e->host.register_font(path)) return JS_NULL;
    JSValue a = JS_NewArray(ctx);
    for (uint32_t i = 0; i < names.size(); ++i) JS_SetPropertyUint32(ctx, a, i, new_string(ctx, names[i]));
    return a;
}

JSValue utils_MD5(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return new_string(ctx, md5_hex(arg_str(ctx, argc, argv, 0))); }

JSValue utils_CRC32(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string text = arg_str(ctx, argc, argv, 0);
    return JS_NewUint32(ctx, crc32(arg_bool(ctx, argc, argv, 1, true) ? text : low_bytes(text)));
}

JSValue utils_GetFolderSizeAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const int task = e->nextTask++;
    std::shared_ptr<bool> token = e->alive;
    e->host.folder_size(fix_path(arg_str(ctx, argc, argv, 0)), [token, e, task](FolderSize r) {
        if (!*token) return;
        JSValue args[4] = { JS_NewInt32(e->ctx, task), JS_NewBool(e->ctx, r.ok), JS_NewFloat64(e->ctx, r.bytes), new_string(e->ctx, r.error) };
        e->call("on_get_folder_size_done", 4, args);
        for (JSValue& v : args) JS_FreeValue(e->ctx, v);
    });
    return JS_NewInt32(ctx, task);
}

JSValue utils_GetFolderSizeAsyncV2(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.folder_size(fix_path(arg_str(ctx, argc, argv, 0)), [token, e, id](FolderSize r) {
        if (*token) e->settle_promise(id, r.ok ? JS_NewFloat64(e->ctx, r.bytes) : new_string(e->ctx, r.error), r.ok);
    });
    return promise;
}

JSValue utils_IsOS64Bit(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.os_64bit()); }

const JSCFunctionListEntry kUtilsFuncs[] = {
    JS_CFUNC_DEF("DetectCharset", 1, utils_DetectCharset),
    JS_CFUNC_DEF("GetSysColour", 1, utils_GetSysColour),
    JS_CFUNC_DEF("ColourPicker", 2, utils_ColourPicker),
    JS_CFUNC_DEF("GetAlbumArtAsync", 3, utils_GetAlbumArtAsync),
    JS_CFUNC_DEF("GetAlbumArtV2", 3, utils_GetAlbumArtV2),
    JS_CFUNC_DEF("GetAlbumArtAsyncV2", 3, utils_GetAlbumArtAsyncV2),
    JS_CFUNC_DEF("GetWaveformAsync", 2, utils_GetWaveformAsync<false>),
    JS_CFUNC_DEF("GetWaveformAsyncV2", 2, utils_GetWaveformAsync<true>),
    JS_CFUNC_DEF("IsKeyPressed", 1, utils_IsKeyPressed),
    JS_CFUNC_DEF("CheckComponent", 2, utils_CheckComponent),
    JS_CFUNC_DEF("CheckFont", 1, utils_CheckFont),
    JS_CFUNC_DEF("SplitFilePath", 1, utils_SplitFilePath),
    JS_CFUNC_DEF("FileTest", 2, utils_FileTest),
    JS_CFUNC_DEF("IsFile", 1, utils_file<FileQuery::File>),
    JS_CFUNC_DEF("IsDirectory", 1, utils_file<FileQuery::Directory>),
    JS_CFUNC_DEF("FileExists", 1, utils_file<FileQuery::Exists>),
    JS_CFUNC_DEF("GetFileSize", 1, utils_file<FileQuery::Size>),
    JS_CFUNC_DEF("ReadTextFile", 2, utils_ReadTextFile),
    JS_CFUNC_DEF("WriteTextFile", 2, utils_WriteTextFile),
    JS_CFUNC_DEF("ReadINI", 4, utils_ReadINI),
    JS_CFUNC_DEF("WriteINI", 4, utils_WriteINI),
    JS_CFUNC_DEF("Glob", 3, utils_Glob),
    JS_CFUNC_DEF("FormatDuration", 1, utils_FormatDuration),
    JS_CFUNC_DEF("FormatFileSize", 1, utils_FormatFileSize),
    JS_CFUNC_DEF("GetSystemMetrics", 1, utils_GetSystemMetrics),
    JS_CFUNC_DEF("InputBox", 5, utils_InputBox),
    JS_CFUNC_DEF("LoadFont", 1, utils_LoadFont),
    JS_CFUNC_DEF("MD5", 1, utils_MD5),
    JS_CFUNC_DEF("CRC32", 2, utils_CRC32),
    JS_CFUNC_DEF("GetFolderSizeAsync", 1, utils_GetFolderSizeAsync),
    JS_CFUNC_DEF("GetFolderSizeAsyncV2", 1, utils_GetFolderSizeAsyncV2),
    JS_CGETSET_DEF("IsOS64Bit", utils_IsOS64Bit, nullptr),
    JS_PROP_STRING_DEF("Version", "1.6.1", 0),
};

JSValue plman_PlaylistCount(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->host.playlist_count()); }
JSValue plman_ActivePlaylist(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->host.active_playlist()); }
JSValue plman_SetActivePlaylist(JSContext* ctx, JSValueConst, JSValueConst v) {
    int32_t p = -1;
    if (JS_ToInt32(ctx, &p, v) == 0) I(ctx)->host.set_active_playlist(p);
    return JS_UNDEFINED;
}
JSValue plman_PlayingPlaylist(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->host.playing_playlist()); }

JSValue plman_GetPlaylistName(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string n = I(ctx)->host.playlist_name(arg_int(ctx, argc, argv, 0, -1));
    return JS_NewStringLen(ctx, n.data(), n.size());
}

JSValue plman_GetGUID(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string g = I(ctx)->host.playlist_guid(arg_int(ctx, argc, argv, 0, -1));
    return JS_NewStringLen(ctx, g.data(), g.size());
}

JSValue plman_FindByGUID(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.find_playlist_by_guid(arg_str(ctx, argc, argv, 0)));
}

JSValue plman_FindOrCreatePlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const bool unlocked = argc > 1 && JS_ToBool(ctx, argv[1]) > 0;
    return JS_NewInt32(ctx, I(ctx)->host.find_or_create_playlist(arg_str(ctx, argc, argv, 0), unlocked));
}

JSValue plman_ClearPlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.clear_playlist(arg_int(ctx, argc, argv, 0, -1));
    return JS_UNDEFINED;
}

JSValue plman_InsertPlaylistItems(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Tracks* l = arg_tracks(ctx, argc, argv, 2);
    if (!l) return JS_EXCEPTION;
    const bool select = argc > 3 && JS_ToBool(ctx, argv[3]) > 0;
    I(ctx)->host.insert_playlist_items(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1, 0), *l, select);
    return JS_UNDEFINED;
}

JSValue plman_ExecutePlaylistDefaultAction(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.execute_default_action(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1, 0));
    return JS_UNDEFINED;
}

JSValue plman_PlaylistItemCount(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.playlist_item_count(arg_int(ctx, argc, argv, 0, -1)));
}

template <bool Selected>
JSValue plman_GetItems(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return new_list(ctx, I(ctx)->host.playlist_items(arg_int(ctx, argc, argv, 0, -1), Selected));
}

JSValue plman_IsPlaylistItemSelected(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const auto sel = I(ctx)->host.playlist_selection(arg_int(ctx, argc, argv, 0, -1));
    const int i = arg_int(ctx, argc, argv, 1, -1);
    return JS_NewBool(ctx, i >= 0 && i < (int)sel.size() && sel[(size_t)i]);
}

JSValue plman_SetPlaylistSelection(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_playlist_selection(arg_int(ctx, argc, argv, 0, -1), arg_ints(ctx, argc, argv, 1), arg_bool(ctx, argc, argv, 2));
    return JS_UNDEFINED;
}

JSValue plman_SetPlaylistSelectionSingle(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_playlist_selection(arg_int(ctx, argc, argv, 0, -1), { arg_int(ctx, argc, argv, 1, -1) }, arg_bool(ctx, argc, argv, 2));
    return JS_UNDEFINED;
}

JSValue plman_ClearPlaylistSelection(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.clear_playlist_selection(arg_int(ctx, argc, argv, 0, -1));
    return JS_UNDEFINED;
}

JSValue plman_RemovePlaylistSelection(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.remove_playlist_selection(arg_int(ctx, argc, argv, 0, -1), arg_bool(ctx, argc, argv, 1));
    return JS_UNDEFINED;
}

JSValue plman_MovePlaylistSelection(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.move_playlist_selection(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1));
    return JS_UNDEFINED;
}

JSValue plman_GetPlaylistFocusItemIndex(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.playlist_focus(arg_int(ctx, argc, argv, 0, -1)));
}

JSValue plman_SetPlaylistFocusItem(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_playlist_focus(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1, -1));
    return JS_UNDEFINED;
}

JSValue plman_SetPlaylistFocusItemByHandle(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 1);
    if (!t) return JS_EXCEPTION;
    const int p = arg_int(ctx, argc, argv, 0, -1);
    const int i = index_in(ctx, I(ctx)->host.playlist_items(p, false), t);
    if (i >= 0) I(ctx)->host.set_playlist_focus(p, i);
    return JS_UNDEFINED;
}

JSValue plman_EnsurePlaylistItemVisible(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.ensure_visible(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1, -1));
    return JS_UNDEFINED;
}

JSValue plman_CreatePlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.create_playlist(arg_int(ctx, argc, argv, 0, -1), arg_str(ctx, argc, argv, 1)));
}

JSValue plman_DuplicatePlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.duplicate_playlist(arg_int(ctx, argc, argv, 0, -1), arg_str(ctx, argc, argv, 1)));
}

template <bool Switch>
JSValue plman_RemovePlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.remove_playlist(arg_int(ctx, argc, argv, 0, -1), Switch));
}

JSValue plman_RenamePlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.rename_playlist(arg_int(ctx, argc, argv, 0, -1), arg_str(ctx, argc, argv, 1)));
}

JSValue plman_MovePlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.move_playlist(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1, -1)));
}

JSValue plman_IsAutoPlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.playlist_is_auto(arg_int(ctx, argc, argv, 0, -1)));
}

JSValue plman_IsPlaylistLocked(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.playlist_is_locked(arg_int(ctx, argc, argv, 0, -1)));
}

JSValue plman_GetPlaylistLockedActions(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const int p = arg_int(ctx, argc, argv, 0, -1);
    if (p < 0 || p >= I(ctx)->host.playlist_count()) return JS_ThrowRangeError(ctx, "GetPlaylistLockedActions: no playlist %d", p);
    JSValue arr = JS_NewArray(ctx);
    uint32_t i = 0;
    for (const std::string& a : lock_actions_of(I(ctx)->host.playlist_lock_mask(p))) JS_SetPropertyUint32(ctx, arr, i++, new_string(ctx, a));
    return arr;
}

JSValue plman_GetPlaylistLockName(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const int p = arg_int(ctx, argc, argv, 0, -1);
    if (p < 0 || p >= I(ctx)->host.playlist_count()) return JS_ThrowRangeError(ctx, "GetPlaylistLockName: no playlist %d", p);
    return new_string(ctx, I(ctx)->host.playlist_lock_name(p));
}

JSValue plman_SetPlaylistLockedActions(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const int p = arg_int(ctx, argc, argv, 0, -1);
    if (p < 0 || p >= I(ctx)->host.playlist_count()) return JS_ThrowRangeError(ctx, "SetPlaylistLockedActions: no playlist %d", p);
    if (argc < 2 || !JS_IsArray(argv[1])) return JS_ThrowTypeError(ctx, "SetPlaylistLockedActions: argument 2 is not an array");
    std::string unknown;
    const unsigned mask = lock_mask_of(arg_strings(ctx, argc, argv, 1), unknown);
    if (!unknown.empty()) return JS_ThrowRangeError(ctx, "SetPlaylistLockedActions: unknown action '%s'", unknown.c_str());
    if (!I(ctx)->host.set_playlist_lock(p, mask))
        return throw_api_error(ctx, "SetPlaylistLockedActions: playlist %d is locked by another component", p);
    return JS_UNDEFINED;
}

JSValue plman_CreateAutoPlaylist(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewInt32(ctx, I(ctx)->host.create_autoplaylist(arg_int(ctx, argc, argv, 0, -1), arg_str(ctx, argc, argv, 1),
                                                             arg_str(ctx, argc, argv, 2), arg_str(ctx, argc, argv, 3),
                                                             arg_int(ctx, argc, argv, 4)));
}

JSValue plman_ShowAutoPlaylistUI(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.show_autoplaylist_ui(arg_int(ctx, argc, argv, 0, -1));
    return JS_UNDEFINED;
}

JSValue plman_PlaybackOrder(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->host.playback_order()); }
JSValue plman_SetPlaybackOrder(JSContext* ctx, JSValueConst, JSValueConst v) {
    int32_t o = 0;
    if (JS_ToInt32(ctx, &o, v) == 0) I(ctx)->host.set_playback_order(o);
    return JS_UNDEFINED;
}

JSValue plman_GetPlayingItemLocation(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    const ItemLocation loc = I(ctx)->host.playing_location();
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "IsValid", JS_NewBool(ctx, loc.playlist >= 0 && loc.item >= 0));
    set_int(ctx, o, "PlaylistIndex", loc.playlist);
    set_int(ctx, o, "PlaylistItemIndex", loc.item);
    return o;
}

JSValue plman_SortByFormat(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.sort_playlist(arg_int(ctx, argc, argv, 0, -1), arg_str(ctx, argc, argv, 1), arg_bool(ctx, argc, argv, 2)));
}

JSValue plman_SortByFormatV2(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsHost& h = I(ctx)->host;
    const int p = arg_int(ctx, argc, argv, 0, -1);
    if (p < 0 || p >= h.playlist_count()) return JS_FALSE;
    const Tracks items = h.playlist_items(p, false);
    return JS_NewBool(ctx, h.reorder_playlist(p, sorted_order(h.format_tracks(arg_str(ctx, argc, argv, 1), items), arg_int(ctx, argc, argv, 2, 1))));
}

JSValue plman_AddLocations(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto paths = arg_strings(ctx, argc, argv, 1);
    for (auto& p : paths) p = fix_path(p);
    I(ctx)->host.add_locations(arg_int(ctx, argc, argv, 0, -1), paths, arg_bool(ctx, argc, argv, 2));
    return JS_UNDEFINED;
}

JSValue plman_UndoBackup(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.undo_backup(arg_int(ctx, argc, argv, 0, -1));
    return JS_UNDEFINED;
}

JSValue plman_AddItemToPlaybackQueue(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    I(ctx)->host.queue_add(t);
    return JS_UNDEFINED;
}

JSValue plman_AddPlaylistItemToPlaybackQueue(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.queue_add_playlist_item(arg_int(ctx, argc, argv, 0, -1), arg_int(ctx, argc, argv, 1, -1));
    return JS_UNDEFINED;
}

JSValue plman_FlushPlaybackQueue(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    I(ctx)->host.queue_flush();
    return JS_UNDEFINED;
}

JSValue plman_GetPlaybackQueueHandles(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    Tracks out;
    for (auto& q : I(ctx)->host.queue_items()) out.push_back(q.track);
    return new_list(ctx, std::move(out));
}

JSValue plman_GetPlaybackQueueContents(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JSValue arr = JS_NewArray(ctx);
    uint32_t i = 0;
    for (auto& q : I(ctx)->host.queue_items()) {
        JSValue o = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, o, "Handle", new_handle(ctx, q.track));
        JS_SetPropertyStr(ctx, o, "PlaylistIndex", JS_NewInt32(ctx, q.playlist));
        JS_SetPropertyStr(ctx, o, "PlaylistItemIndex", JS_NewInt32(ctx, q.item));
        JS_SetPropertyUint32(ctx, arr, i++, o);
    }
    return arr;
}

JSValue plman_FindPlaybackQueueItemIndex(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    TrackPtr t = arg_track(ctx, argc, argv, 0);
    if (!t) return JS_EXCEPTION;
    const int p = arg_int(ctx, argc, argv, 1, -1), item = arg_int(ctx, argc, argv, 2, -1);
    auto& host = I(ctx)->host;
    const auto items = host.queue_items();
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].playlist == p && items[i].item == item && (items[i].track == t || host.same_track(items[i].track, t))) return JS_NewInt32(ctx, (int)i);
    return JS_NewInt32(ctx, -1);
}

JSValue plman_RemoveItemFromPlaybackQueue(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.queue_remove({ arg_int(ctx, argc, argv, 0, -1) });
    return JS_UNDEFINED;
}

JSValue plman_RemoveItemsFromPlaybackQueue(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.queue_remove(arg_ints(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

const JSCFunctionListEntry kPlmanFuncs[] = {
    JS_CGETSET_DEF("PlaylistCount", plman_PlaylistCount, nullptr),
    JS_CGETSET_DEF("ActivePlaylist", plman_ActivePlaylist, plman_SetActivePlaylist),
    JS_CGETSET_DEF("PlayingPlaylist", plman_PlayingPlaylist, nullptr),
    JS_CFUNC_DEF("GetPlaylistName", 1, plman_GetPlaylistName),
    JS_CFUNC_DEF("GetGUID", 1, plman_GetGUID),
    JS_CFUNC_DEF("FindByGUID", 1, plman_FindByGUID),
    JS_CFUNC_DEF("FindOrCreatePlaylist", 2, plman_FindOrCreatePlaylist),
    JS_CFUNC_DEF("ClearPlaylist", 1, plman_ClearPlaylist),
    JS_CFUNC_DEF("InsertPlaylistItems", 4, plman_InsertPlaylistItems),
    JS_CFUNC_DEF("AddLocations", 3, plman_AddLocations),
    JS_CFUNC_DEF("ExecutePlaylistDefaultAction", 2, plman_ExecutePlaylistDefaultAction),
    JS_CFUNC_DEF("PlaylistItemCount", 1, plman_PlaylistItemCount),
    JS_CFUNC_DEF("GetPlaylistItems", 1, plman_GetItems<false>),
    JS_CFUNC_DEF("GetPlaylistSelectedItems", 1, plman_GetItems<true>),
    JS_CFUNC_DEF("IsPlaylistItemSelected", 2, plman_IsPlaylistItemSelected),
    JS_CFUNC_DEF("SetPlaylistSelection", 3, plman_SetPlaylistSelection),
    JS_CFUNC_DEF("SetPlaylistSelectionSingle", 3, plman_SetPlaylistSelectionSingle),
    JS_CFUNC_DEF("ClearPlaylistSelection", 1, plman_ClearPlaylistSelection),
    JS_CFUNC_DEF("RemovePlaylistSelection", 2, plman_RemovePlaylistSelection),
    JS_CFUNC_DEF("MovePlaylistSelection", 2, plman_MovePlaylistSelection),
    JS_CFUNC_DEF("GetPlaylistFocusItemIndex", 1, plman_GetPlaylistFocusItemIndex),
    JS_CFUNC_DEF("SetPlaylistFocusItem", 2, plman_SetPlaylistFocusItem),
    JS_CFUNC_DEF("SetPlaylistFocusItemByHandle", 2, plman_SetPlaylistFocusItemByHandle),
    JS_CFUNC_DEF("EnsurePlaylistItemVisible", 2, plman_EnsurePlaylistItemVisible),
    JS_CFUNC_DEF("CreatePlaylist", 2, plman_CreatePlaylist),
    JS_CFUNC_DEF("DuplicatePlaylist", 2, plman_DuplicatePlaylist),
    JS_CFUNC_DEF("RemovePlaylist", 1, plman_RemovePlaylist<false>),
    JS_CFUNC_DEF("RemovePlaylistSwitch", 1, plman_RemovePlaylist<true>),
    JS_CFUNC_DEF("RenamePlaylist", 2, plman_RenamePlaylist),
    JS_CFUNC_DEF("MovePlaylist", 2, plman_MovePlaylist),
    JS_CFUNC_DEF("IsAutoPlaylist", 1, plman_IsAutoPlaylist),
    JS_CFUNC_DEF("IsPlaylistLocked", 1, plman_IsPlaylistLocked),
    JS_CFUNC_DEF("GetPlaylistLockedActions", 1, plman_GetPlaylistLockedActions),
    JS_CFUNC_DEF("GetPlaylistLockName", 1, plman_GetPlaylistLockName),
    JS_CFUNC_DEF("SetPlaylistLockedActions", 2, plman_SetPlaylistLockedActions),
    JS_CFUNC_DEF("CreateAutoPlaylist", 5, plman_CreateAutoPlaylist),
    JS_CFUNC_DEF("ShowAutoPlaylistUI", 1, plman_ShowAutoPlaylistUI),
    JS_CGETSET_DEF("PlaybackOrder", plman_PlaybackOrder, plman_SetPlaybackOrder),
    JS_CFUNC_DEF("GetPlayingItemLocation", 0, plman_GetPlayingItemLocation),
    JS_CFUNC_DEF("SortByFormat", 3, plman_SortByFormat),
    JS_CFUNC_DEF("SortByFormatV2", 3, plman_SortByFormatV2),
    JS_CFUNC_DEF("UndoBackup", 1, plman_UndoBackup),
    JS_CFUNC_DEF("AddItemToPlaybackQueue", 1, plman_AddItemToPlaybackQueue),
    JS_CFUNC_DEF("AddPlaylistItemToPlaybackQueue", 2, plman_AddPlaylistItemToPlaybackQueue),
    JS_CFUNC_DEF("FlushPlaybackQueue", 0, plman_FlushPlaybackQueue),
    JS_CFUNC_DEF("GetPlaybackQueueHandles", 0, plman_GetPlaybackQueueHandles),
    JS_CFUNC_DEF("GetPlaybackQueueContents", 0, plman_GetPlaybackQueueContents),
    JS_CFUNC_DEF("FindPlaybackQueueItemIndex", 3, plman_FindPlaybackQueueItemIndex),
    JS_CFUNC_DEF("RemoveItemFromPlaybackQueue", 1, plman_RemoveItemFromPlaybackQueue),
    JS_CFUNC_DEF("RemoveItemsFromPlaybackQueue", 1, plman_RemoveItemsFromPlaybackQueue),
    JS_CFUNC_DEF("SetActivePlaylistContext", 0, noop),
};

const JSCFunctionListEntry kConsoleFuncs[] = {
    JS_CFUNC_DEF("log", 1, console_log),
};

JSValue window_Width(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->w); }
JSValue window_ID(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->windowId); }
JSValue window_Height(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->h); }

JSValue window_Repaint(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    I(ctx)->host.repaint();
    return JS_UNDEFINED;
}

JSValue window_RepaintRect(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.repaint_rect(arg_rect(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

template <bool Repeat>
JSValue window_SetTimer(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "the first argument must be a function");
    return JS_NewInt32(ctx, I(ctx)->add_timer(argv[0], std::max(10, arg_int(ctx, argc, argv, 1)), Repeat));
}

JSValue window_ClearTimer(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->clear_timer(arg_int(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

JSValue window_GetProperty(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string name = arg_str(ctx, argc, argv, 0);
    JSValueConst props = e->properties();
    JSAtom atom = JS_NewAtomLen(ctx, name.data(), name.size());
    JSValue out = JS_NULL;
    if (JS_GetOwnProperty(ctx, nullptr, props, atom) > 0) out = JS_GetProperty(ctx, props, atom);
    else if (argc > 1 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
        JS_SetProperty(ctx, props, atom, JS_DupValue(ctx, argv[1]));
        e->propsDirty = true;
        out = JS_DupValue(ctx, argv[1]);
    }
    JS_FreeAtom(ctx, atom);
    return out;
}

JSValue window_SetProperty(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string name = arg_str(ctx, argc, argv, 0);
    JSValueConst props = e->properties();
    JSAtom atom = JS_NewAtomLen(ctx, name.data(), name.size());
    if (argc < 2 || JS_IsUndefined(argv[1]) || JS_IsNull(argv[1])) JS_DeleteProperty(ctx, props, atom, 0);
    else JS_SetProperty(ctx, props, atom, JS_DupValue(ctx, argv[1]));
    JS_FreeAtom(ctx, atom);
    e->propsDirty = true;
    return JS_UNDEFINED;
}

std::string to_json(JSContext* ctx, JSValueConst v);

JSValue window_ShowProperties(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    JsEngine::Impl* e = I(ctx);
    std::string json = "{}";
    if (JS_IsObject(e->props)) {
        JSValue s = JS_JSONStringify(ctx, e->props, JS_UNDEFINED, JS_NewInt32(ctx, 2));
        if (JS_IsString(s)) json = to_string(ctx, s);
        JS_FreeValue(ctx, s);
    }
    e->host.edit_properties(json);
    return JS_UNDEFINED;
}

std::string to_json(JSContext* ctx, JSValueConst v) {
    if (JS_IsUndefined(v)) return {};
    JSValue json = JS_JSONStringify(ctx, v, JS_UNDEFINED, JS_UNDEFINED);
    if (JS_IsException(json)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return {};
    }
    std::string out = JS_IsString(json) ? to_string(ctx, json) : std::string();
    JS_FreeValue(ctx, json);
    return out;
}

JSValue from_json(JSContext* ctx, const std::string& json) {
    if (json.empty()) return JS_UNDEFINED;
    JSValue v = JS_ParseJSON(ctx, json.data(), json.size(), "<json>");
    if (JS_IsException(v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_UNDEFINED;
    }
    return v;
}

JSValue native_notify(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::vector<JsHost::NotifyItem> items;
    int64_t n = 0;
    if (argc > 2 && JS_IsArray(argv[2]) && JS_GetLength(ctx, argv[2], &n) == 0)
        for (int64_t i = 0; i < n; ++i) {
            JSValue v = JS_GetPropertyUint32(ctx, argv[2], (uint32_t)i);
            JsHost::NotifyItem item;
            if (TrackPtr* t = handle_of(v)) {
                item.tracks.push_back(*t);
                item.single = true;
            } else if (Tracks* l = list_of(v)) {
                item.tracks = *l;
            }
            items.push_back(std::move(item));
            JS_FreeValue(ctx, v);
        }
    I(ctx)->host.notify_others(arg_str(ctx, argc, argv, 0), arg_str(ctx, argc, argv, 1), items);
    return JS_UNDEFINED;
}

JSValue native_className(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1 || !JS_IsObject(argv[0])) return new_string(ctx, "");
    const JSClassID id = JS_GetClassID(argv[0]);
    const std::pair<JSClassID, const char*> names[] = { { g_grClass, "GdiGraphics" }, { g_fontClass, "GdiFont" },
                                                        { g_tfClass, "FbTitleFormat" }, { g_handleClass, "FbMetadbHandle" },
                                                        { g_listClass, "FbMetadbHandleList" }, { g_bitmapClass, "GdiBitmap" },
                                                        { g_infoClass, "FbFileInfo" }, { g_menuClass, "MenuObject" },
                                                        { g_menuManagerClass, "MenuManager" } };
    for (const auto& [cls, name] : names)
        if (id == cls) return new_string(ctx, name);
    return new_string(ctx, "");
}

JSValue native_kind(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1) return new_string(ctx, "");
    return new_string(ctx, handle_of(argv[0]) ? "handle" : list_of(argv[0]) ? "list" : "");
}

template <void (JsHost::*Fn)()>
JSValue window_host(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    (I(ctx)->host.*Fn)();
    return JS_UNDEFINED;
}

JSValue window_IsVisible(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.visible()); }
JSValue window_IsFocused(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.focused()); }
JSValue window_IsDark(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.dark_mode()); }
JSValue window_IsTransparent(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.panels_ui_transparent()); }
JSValue window_InstanceType(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, 1); }

template <int JsEngine::Impl::*Field>
JSValue window_GetInt(JSContext* ctx, JSValueConst) { return JS_NewInt32(ctx, I(ctx)->*Field); }
template <int JsEngine::Impl::*Field>
JSValue window_SetInt(JSContext* ctx, JSValueConst, JSValueConst v) {
    int32_t x = 0;
    if (JS_ToInt32(ctx, &x, v) == 0) I(ctx)->*Field = x;
    return JS_UNDEFINED;
}

std::string panel_name(JsEngine::Impl* e) { return e->scriptName.empty() ? std::string("JS Panel #") + std::to_string(e->windowId) : e->scriptName; }

JSValue window_Name(JSContext* ctx, JSValueConst) { return new_string(ctx, panel_name(I(ctx))); }

JSValue window_ScriptInfo(JSContext* ctx, JSValueConst) {
    JsEngine::Impl* e = I(ctx);
    JSValue o = JS_NewObject(ctx);
    set_str(ctx, o, "Name", panel_name(e));
    set_str(ctx, o, "Author", e->scriptAuthor);
    set_str(ctx, o, "Version", e->scriptVersion);
    if (!e->files.empty()) set_str(ctx, o, "Path", std::filesystem::path(e->files.front()).make_preferred().string());
    if (const std::filesystem::path dir = package_dir(e); !dir.empty()) set_str(ctx, o, "PackageId", dir.filename().string());
    return o;
}

JSValue window_DefineScript(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    e->scriptName = arg_str(ctx, argc, argv, 0);
    if (argc > 1 && JS_IsObject(argv[1])) {
        for (auto [key, field] : { std::pair{ "author", &e->scriptAuthor }, std::pair{ "version", &e->scriptVersion } }) {
            JSValue v = JS_GetPropertyStr(ctx, argv[1], key);
            if (!JS_IsUndefined(v)) *field = to_string(ctx, v);
            JS_FreeValue(ctx, v);
        }
    }
    return JS_UNDEFINED;
}

JSMemoryUsage memory(JSContext* ctx) {
    JSMemoryUsage m{};
    JS_ComputeMemoryUsage(JS_GetRuntime(ctx), &m);
    return m;
}

JSValue window_MemoryLimit(JSContext* ctx, JSValueConst) { return JS_NewFloat64(ctx, (double)JsEngine::kMemoryLimit); }
JSValue window_MemoryUsage(JSContext* ctx, JSValueConst) { return JS_NewFloat64(ctx, (double)memory(ctx).malloc_size); }

JSValue window_JsMemoryStats(JSContext* ctx, JSValueConst) {
    const double used = (double)memory(ctx).malloc_size;
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "MemoryUsage", JS_NewFloat64(ctx, used));
    JS_SetPropertyStr(ctx, o, "TotalMemoryUsage", JS_NewFloat64(ctx, used));
    JS_SetPropertyStr(ctx, o, "TotalMemoryLimit", JS_NewFloat64(ctx, (double)JsEngine::kMemoryLimit));
    return o;
}

template <bool Cui>
JSValue window_GetColour(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    using U = UiColour;
    static const U dui[] = { U::Text, U::Background, U::Highlight, U::Selection };
    static const U cui[] = { U::Text, U::SelectionText, U::Text, U::Background, U::Selection, U::InactiveSelection, U::Highlight };
    static const uint32_t fallback[] = { 0xffe0e0e0, 0xff1e1e1e, 0xff6cb4ff, 0xff2f4f6f, 0xffffffff, 0xff3a3a3a };
    const int t = arg_int(ctx, argc, argv, 0);
    const U* table = Cui ? cui : dui;
    const int n = Cui ? (int)std::size(cui) : (int)std::size(dui);
    const U kind = t >= 0 && t < n ? table[t] : table[0];
    uint32_t argb = fallback[(int)kind];
    I(ctx)->host.ui_colour(kind, argb);
    return JS_NewUint32(ctx, argb);
}

template <bool Cui>
JSValue window_GetFont(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    int kind = arg_int(ctx, argc, argv, 0);
    if (Cui) kind = kind == 0 ? 2 : 0;
    else if (kind < 0 || kind > 5) kind = 0;
    UiFont f{ kind == 5 ? "Consolas" : "", 12, 0 };
    I(ctx)->host.ui_font(kind, f);
    JSValue obj = JS_NewObjectClass(ctx, (int)g_fontClass);
    if (JS_IsException(obj)) return obj;
    JS_SetOpaque(obj, new FontSpec(font_spec(f.face, f.px, f.style)));
    return obj;
}

const JSCFunctionListEntry kWindowFuncs[] = {
    JS_CGETSET_DEF("Width", window_Width, nullptr),
    JS_CGETSET_DEF("ID", window_ID, nullptr),
    JS_CGETSET_DEF("Height", window_Height, nullptr),
    JS_CFUNC_DEF("Repaint", 0, window_Repaint),
    JS_CFUNC_DEF("RepaintRect", 4, window_RepaintRect),
    JS_CFUNC_DEF("SetInterval", 2, window_SetTimer<true>),
    JS_CFUNC_DEF("SetTimeout", 2, window_SetTimer<false>),
    JS_CFUNC_DEF("ClearInterval", 1, window_ClearTimer),
    JS_CFUNC_DEF("ClearTimeout", 1, window_ClearTimer),
    JS_CFUNC_DEF("GetProperty", 2, window_GetProperty),
    JS_CFUNC_DEF("SetProperty", 2, window_SetProperty),
    JS_CFUNC_DEF("Reload", 0, window_host<&JsHost::reload_script>),
    JS_CFUNC_DEF("EditScript", 0, window_host<&JsHost::edit_script>),
    JS_CFUNC_DEF("ShowConfigure", 0, window_host<&JsHost::edit_script>),
    JS_CFUNC_DEF("ShowProperties", 0, window_ShowProperties),
    JS_CFUNC_DEF("SetCursor", 1, window_SetCursor),
    JS_CFUNC_DEF("CreatePopupMenu", 0, window_CreatePopupMenu),
    JS_CGETSET_DEF("IsVisible", window_IsVisible, nullptr),
    JS_CGETSET_DEF("IsFocused", window_IsFocused, nullptr),
    JS_CGETSET_DEF("IsDark", window_IsDark, nullptr),
    JS_CGETSET_DEF("IsTransparent", window_IsTransparent, nullptr),
    JS_CGETSET_DEF("InstanceType", window_InstanceType, nullptr),
    JS_CGETSET_DEF("DlgCode", window_GetInt<&JsEngine::Impl::dlgCode>, window_SetInt<&JsEngine::Impl::dlgCode>),
    JS_CGETSET_DEF("MinWidth", window_GetInt<&JsEngine::Impl::minW>, window_SetInt<&JsEngine::Impl::minW>),
    JS_CGETSET_DEF("MinHeight", window_GetInt<&JsEngine::Impl::minH>, window_SetInt<&JsEngine::Impl::minH>),
    JS_CGETSET_DEF("MaxWidth", window_GetInt<&JsEngine::Impl::maxW>, window_SetInt<&JsEngine::Impl::maxW>),
    JS_CGETSET_DEF("MaxHeight", window_GetInt<&JsEngine::Impl::maxH>, window_SetInt<&JsEngine::Impl::maxH>),
    JS_CGETSET_DEF("ScriptInfo", window_ScriptInfo, nullptr),
    JS_PROP_STRING_DEF("Parent", "foo_js_panel", 0),
    JS_PROP_BOOL_DEF("IsUnload", false, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF("Name", window_Name, nullptr),
    JS_CFUNC_DEF("DefineScript", 2, window_DefineScript),
    JS_CFUNC_DEF("DefinePanel", 2, window_DefineScript),
    JS_CGETSET_DEF("MemoryLimit", window_MemoryLimit, nullptr),
    JS_CGETSET_DEF("TotalMemoryUsage", window_MemoryUsage, nullptr),
    JS_CGETSET_DEF("PanelMemoryUsage", window_MemoryUsage, nullptr),
    JS_CGETSET_DEF("JsMemoryStats", window_JsMemoryStats, nullptr),
    JS_CFUNC_DEF("GetColourCUI", 1, window_GetColour<true>),
    JS_CFUNC_DEF("GetColourDUI", 1, window_GetColour<false>),
    JS_CFUNC_DEF("GetFontCUI", 1, window_GetFont<true>),
    JS_CFUNC_DEF("GetFontDUI", 1, window_GetFont<false>),
};

std::filesystem::path native_path(JSContext* ctx, int argc, JSValueConst* argv, int i) { return fs_path(fix_path(arg_str(ctx, argc, argv, i))); }


double epoch_ms(std::filesystem::file_time_type t) {
    using namespace std::chrono;
    const auto sys = time_point_cast<milliseconds>(t - std::filesystem::file_time_type::clock::now() + system_clock::now());
    return (double)sys.time_since_epoch().count();
}

JSValue entry_object(JSContext* ctx, const std::filesystem::path& p) {
    std::error_code ec;
    const auto st = std::filesystem::status(p, ec);
    if (ec || !std::filesystem::exists(st)) return JS_NULL;
    JSValue o = JS_NewObject(ctx);
    set_str(ctx, o, "name", fs_utf8(p.filename()));
    set_str(ctx, o, "path", fs_utf8(p));
    const bool dir = std::filesystem::is_directory(st);
    JS_SetPropertyStr(ctx, o, "dir", JS_NewBool(ctx, dir));
    const auto size = dir ? 0 : std::filesystem::file_size(p, ec);
    JS_SetPropertyStr(ctx, o, "size", JS_NewFloat64(ctx, ec ? 0.0 : (double)size));
    const auto mt = std::filesystem::last_write_time(p, ec);
    JS_SetPropertyStr(ctx, o, "mtime", JS_NewFloat64(ctx, ec ? 0.0 : epoch_ms(mt)));
    return o;
}

JSValue native_stat(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return entry_object(ctx, native_path(ctx, argc, argv, 0)); }

JSValue native_list(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JSValue arr = JS_NewArray(ctx);
    std::error_code ec;
    std::vector<std::filesystem::path> entries;
    for (std::filesystem::directory_iterator it(native_path(ctx, argc, argv, 0), ec), end; !ec && it != end; it.increment(ec)) entries.push_back(it->path());
    std::sort(entries.begin(), entries.end());
    uint32_t i = 0;
    for (const auto& e : entries) {
        JSValue o = entry_object(ctx, e);
        if (JS_IsNull(o)) continue;
        JS_SetPropertyUint32(ctx, arr, i++, o);
    }
    return arr;
}

JSValue native_mkdir(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 0)) return JS_FALSE;
    std::error_code ec;
    return JS_NewBool(ctx, std::filesystem::create_directories(native_path(ctx, argc, argv, 0), ec) && !ec);
}

JSValue native_remove(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 0)) return JS_FALSE;
    std::error_code ec;
    const auto p = native_path(ctx, argc, argv, 0);
    const bool done = arg_bool(ctx, argc, argv, 1) ? std::filesystem::remove_all(p, ec) > 0 : std::filesystem::remove(p, ec);
    return JS_NewBool(ctx, done && !ec);
}

JSValue native_rename(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 0) || !writable(ctx, argc, argv, 1)) return JS_FALSE;
    std::error_code ec;
    std::filesystem::rename(native_path(ctx, argc, argv, 0), native_path(ctx, argc, argv, 1), ec);
    return JS_NewBool(ctx, !ec);
}

JSValue native_copy(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 1)) return JS_FALSE;
    std::error_code ec;
    const auto opts = std::filesystem::copy_options::recursive |
                      (arg_bool(ctx, argc, argv, 2, true) ? std::filesystem::copy_options::overwrite_existing : std::filesystem::copy_options::skip_existing);
    std::filesystem::copy(native_path(ctx, argc, argv, 0), native_path(ctx, argc, argv, 1), opts, ec);
    return JS_NewBool(ctx, !ec);
}

JSValue native_readText(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string path = fix_path(arg_str(ctx, argc, argv, 0));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(fs_path(path), ec)) return JS_NULL;
    return new_string(ctx, decode_text(read_file(path)));
}

JSValue native_writeText(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string path = fix_path(arg_str(ctx, argc, argv, 0)), text = arg_str(ctx, argc, argv, 1);
    if (!writable(ctx, argc, argv, 0)) return JS_FALSE;
    FILE* f = fs_open(path, arg_bool(ctx, argc, argv, 2) ? "ab" : "wb");
    if (!f) return JS_FALSE;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    fclose(f);
    return JS_NewBool(ctx, ok);
}

HttpRequest http_args(JSContext* ctx, int argc, JSValueConst* argv) {
    HttpRequest r;
    r.method = arg_str(ctx, argc, argv, 0);
    for (char& c : r.method) c = (char)std::toupper((unsigned char)c);
    r.url = arg_str(ctx, argc, argv, 1);
    int64_t n = 0;
    if (argc > 2 && JS_IsArray(argv[2]) && JS_GetLength(ctx, argv[2], &n) == 0)
        for (int64_t i = 0; i < n; ++i) {
            JSValue v = JS_GetPropertyUint32(ctx, argv[2], (uint32_t)i);
            r.headers.push_back(to_string(ctx, v));
            JS_FreeValue(ctx, v);
        }
    if (argc > 3 && !JS_IsUndefined(argv[3]) && !JS_IsNull(argv[3])) r.body = to_string(ctx, argv[3]);
    return r;
}

JSValue response_object(JSContext* ctx, const HttpResponse& r) {
    JSValue o = JS_NewObject(ctx);
    set_int(ctx, o, "status", r.status);
    set_str(ctx, o, "text", r.text);
    set_str(ctx, o, "error", r.error);
    JSValue headers = JS_NewObject(ctx);
    for (const auto& [k, v] : r.headers) set_str(ctx, headers, k.c_str(), v);
    JS_SetPropertyStr(ctx, o, "headers", headers);
    return o;
}

JSValue native_http(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const HttpRequest req = http_args(ctx, argc, argv);
    return response_object(ctx, e->modal([&] { return e->host.http_request_sync(req); }));
}

JSValue native_httpAsync(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    std::shared_ptr<bool> token = e->alive;
    e->host.http_request(http_args(ctx, argc, argv), [token, e, id](HttpResponse r) {
        if (*token) e->settle_promise(id, response_object(e->ctx, r));
    });
    return promise;
}

JSValue native_recycler(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsHost& host = I(ctx)->host;
    const std::string op = arg_str(ctx, argc, argv, 0);
    const int index = arg_int(ctx, argc, argv, 1);
    if (op == "count") return JS_NewInt32(ctx, host.recycler_count());
    if (op == "name") return new_string(ctx, host.recycler_name(index));
    if (op == "items") return new_list(ctx, host.recycler_items(index));
    if (op == "restore") host.recycler_restore(index);
    if (op == "purge") {
        std::vector<int> indexes;
        if (argc > 1 && JS_IsArray(argv[1])) {
            int64_t n = 0;
            JS_GetLength(ctx, argv[1], &n);
            for (int64_t i = 0; i < n; ++i) {
                JSValue v = JS_GetPropertyUint32(ctx, argv[1], (uint32_t)i);
                int32_t k = -1;
                JS_ToInt32(ctx, &k, v);
                JS_FreeValue(ctx, v);
                indexes.push_back(k);
            }
        } else if (argc > 1) {
            indexes.push_back(index);
        }
        host.recycler_purge(indexes);
    }
    return JS_UNDEFINED;
}

JSValue native_audioChunk(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    AudioChunk c;
    if (!I(ctx)->host.audio_chunk(arg_num(ctx, argc, argv, 0), arg_num(ctx, argc, argv, 1), c)) return JS_NULL;
    JSValue o = JS_NewObject(ctx);
    set_int(ctx, o, "ChannelCount", c.channels);
    JS_SetPropertyStr(ctx, o, "ChannelConfig", JS_NewUint32(ctx, c.channelConfig));
    set_int(ctx, o, "SampleRate", c.sampleRate);
    set_int(ctx, o, "SampleCount", c.channels > 0 ? (int)(c.data.size() / (size_t)c.channels) : 0);
    JSValue data = JS_NewArray(ctx);
    for (size_t i = 0; i < c.data.size(); ++i) JS_SetPropertyUint32(ctx, data, (uint32_t)i, JS_NewFloat64(ctx, c.data[i]));
    JS_SetPropertyStr(ctx, o, "Data", data);
    return o;
}

JSValue native_audioMeters(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const double chunk = std::clamp(arg_num(ctx, argc, argv, 0), 0.01, 1.0);
    AudioChunk c;
    bool ok = false;
    for (const double span : { 3.0, 0.4, chunk })
        if ((ok = I(ctx)->host.audio_chunk(span, -span, c) && c.channels > 0)) break;
    if (!ok) return JS_NULL;
    const AudioMeters m = compute_meters(c.data, c.channels, c.sampleRate, chunk);
    JSValue o = JS_NewObject(ctx);
    const std::pair<const char*, double> fields[] = { { "leftRms", m.leftRms }, { "rightRms", m.rightRms }, { "rms", m.rms },
                                                      { "leftPeak", m.leftPeak }, { "rightPeak", m.rightPeak },
                                                      { "momentary", m.momentaryLufs }, { "shortTerm", m.shortTermLufs },
                                                      { "correlation", m.correlation } };
    for (const auto& [name, value] : fields) JS_SetPropertyStr(ctx, o, name, JS_NewFloat64(ctx, value));
    return o;
}

JSValue native_download(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    int id = 0;
    JSValue promise = e->new_promise(id);
    if (JS_IsException(promise)) return promise;
    const std::string path = fix_path(arg_str(ctx, argc, argv, 1));
    if (!writable(ctx, argc, argv, 1)) {
        e->settle_promise(id, JS_FALSE);
        return promise;
    }
    std::shared_ptr<bool> token = e->alive;
    e->host.http_request(HttpRequest{ "GET", arg_str(ctx, argc, argv, 0), "", {} }, [token, e, id, path](HttpResponse r) {
        bool ok = false;
        if (r.status == 200 && !r.text.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(fs_path(path).parent_path(), ec);
            if (FILE* f = fs_open(path, "wb")) {
                ok = fwrite(r.text.data(), 1, r.text.size(), f) == r.text.size();
                fclose(f);
            }
        }
        if (*token) e->settle_promise(id, JS_NewBool(e->ctx, ok));
    });
    return promise;
}

JSValue native_mapChinese(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string out = I(ctx)->host.map_chinese(arg_str(ctx, argc, argv, 0), arg_bool(ctx, argc, argv, 1));
    return JS_NewStringLen(ctx, out.data(), out.size());
}

JSValue native_trash(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (!writable(ctx, argc, argv, 0)) return JS_FALSE;
    return JS_NewBool(ctx, I(ctx)->host.move_to_trash(fix_path(arg_str(ctx, argc, argv, 0))));
}

JSValue native_selectionType(JSContext* ctx, JSValueConst, int, JSValueConst*) { return JS_NewInt32(ctx, I(ctx)->host.selection_type()); }

JSValue native_imagePath(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    BitmapPtr* b = argc > 0 ? bitmap_of(argv[0]) : nullptr;
    if (!b || !*b) return new_string(ctx, std::string());
    if (argc > 1) (*b)->path = arg_str(ctx, argc, argv, 1);
    return new_string(ctx, (*b)->path);
}

JSValue native_artStub(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return new_bitmap(ctx, I(ctx)->host.album_art_stub(arg_int(ctx, argc, argv, 0, 0)));
}

JSValue native_shellRun(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.shell_run(fix_path(arg_str(ctx, argc, argv, 0))));
}

JSValue native_clipboard(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc > 0 && !JS_IsUndefined(argv[0])) return JS_NewBool(ctx, I(ctx)->host.set_clipboard_text(arg_str(ctx, argc, argv, 0)));
    return new_string(ctx, I(ctx)->host.clipboard_text());
}

DialogValue dialog_value(JSContext* ctx, JSValueConst v, std::vector<JSValue>& fns, int depth) {
    DialogValue d;
    if (depth > 16) return d;
    if (JS_IsFunction(ctx, v)) {
        d.kind = DialogValue::Kind::Function;
        d.fn = (int)fns.size();
        fns.push_back(JS_DupValue(ctx, v));
    } else if (JS_IsBool(v)) {
        d.kind = DialogValue::Kind::Bool;
        d.number = JS_ToBool(ctx, v) > 0 ? 1 : 0;
    } else if (JS_IsNumber(v)) {
        d.kind = DialogValue::Kind::Number;
        JS_ToFloat64(ctx, &d.number, v);
    } else if (JS_IsString(v)) {
        d.kind = DialogValue::Kind::String;
        d.text = to_string(ctx, v);
    } else if (JS_IsArray(v)) {
        d.kind = DialogValue::Kind::Array;
        int64_t n = 0;
        JS_GetLength(ctx, v, &n);
        for (int64_t i = 0; i < n && i < 10000; ++i) {
            JSValue item = JS_GetPropertyUint32(ctx, v, (uint32_t)i);
            d.items.push_back(dialog_value(ctx, item, fns, depth + 1));
            JS_FreeValue(ctx, item);
        }
    } else if (JS_IsObject(v)) {
        d.kind = DialogValue::Kind::Object;
        JSPropertyEnum* props = nullptr;
        uint32_t n = 0;
        if (JS_GetOwnPropertyNames(ctx, &props, &n, v, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
            for (uint32_t i = 0; i < n; ++i) {
                const char* key = JS_AtomToCString(ctx, props[i].atom);
                JSValue item = JS_GetProperty(ctx, v, props[i].atom);
                d.keys.push_back(key ? key : "");
                d.items.push_back(dialog_value(ctx, item, fns, depth + 1));
                JS_FreeValue(ctx, item);
                JS_FreeCString(ctx, key);
            }
            JS_FreePropertyEnum(ctx, props, n);
        }
    }
    return d;
}

JSValue js_value(JSContext* ctx, const DialogValue& d) {
    switch (d.kind) {
    case DialogValue::Kind::Bool: return JS_NewBool(ctx, d.number != 0);
    case DialogValue::Kind::Number: return JS_NewFloat64(ctx, d.number);
    case DialogValue::Kind::String: return new_string(ctx, d.text);
    case DialogValue::Kind::Array: {
        JSValue a = JS_NewArray(ctx);
        for (uint32_t i = 0; i < d.items.size(); ++i) JS_SetPropertyUint32(ctx, a, i, js_value(ctx, d.items[i]));
        return a;
    }
    case DialogValue::Kind::Object: {
        JSValue o = JS_NewObject(ctx);
        for (size_t i = 0; i < d.items.size() && i < d.keys.size(); ++i) JS_SetPropertyStr(ctx, o, d.keys[i].c_str(), js_value(ctx, d.items[i]));
        return o;
    }
    default: return JS_NULL;
    }
}

JSValue native_htmlDialog(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    HtmlDialog d;
    d.html = arg_str(ctx, argc, argv, 0);
    d.baseDir = fix_path(arg_str(ctx, argc, argv, 1));
    std::vector<JSValue> fns;
    if (argc > 2 && JS_IsObject(argv[2])) {
        JSValueConst o = argv[2];
        const auto num = [&](const char* k, int& out) {
            JSValue v = JS_GetPropertyStr(ctx, o, k);
            int32_t n = 0;
            if (JS_IsNumber(v) && JS_ToInt32(ctx, &n, v) == 0) out = n;
            JS_FreeValue(ctx, v);
        };
        const auto flag = [&](const char* k, bool& out) {
            JSValue v = JS_GetPropertyStr(ctx, o, k);
            if (!JS_IsUndefined(v)) out = JS_ToBool(ctx, v) > 0;
            JS_FreeValue(ctx, v);
        };
        num("width", d.width);
        num("height", d.height);
        num("x", d.x);
        num("y", d.y);
        flag("center", d.center);
        flag("resizable", d.resizable);
        flag("scroll", d.scroll);
        flag("context_menu", d.contextMenu);
        flag("selection", d.selection);
        JSValue data = JS_GetPropertyStr(ctx, o, "data");
        d.data = dialog_value(ctx, data, fns, 0);
        JS_FreeValue(ctx, data);
    }
    const bool shown = e->modal([&] {
        return e->host.html_dialog(d, [&](int fn, const std::vector<DialogValue>& args) {
            if (fn < 0 || fn >= (int)fns.size() || !e->error.empty()) return;
            std::vector<JSValue> argv2;
            for (const auto& a : args) argv2.push_back(js_value(ctx, a));
            JSValue r;
            {
                JsEngine::Impl::Budget b(*e);
                r = JS_Call(ctx, fns[fn], JS_UNDEFINED, (int)argv2.size(), argv2.data());
            }
            if (JS_IsException(r)) e->report_exception();
            else JS_FreeValue(ctx, r);
            for (JSValue v : argv2) JS_FreeValue(ctx, v);
        });
    });
    for (JSValue f : fns) JS_FreeValue(ctx, f);
    return JS_NewBool(ctx, shown);
}

JSValue native_messageBox(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string text = arg_str(ctx, argc, argv, 0), caption = arg_str(ctx, argc, argv, 1);
    const int type = arg_int(ctx, argc, argv, 2);
    return JS_NewInt32(ctx, e->modal([&] { return e->host.message_box(text, caption, type); }));
}

JSValue native_dpi(JSContext* ctx, JSValueConst, int, JSValueConst*) { return JS_NewInt32(ctx, I(ctx)->host.dpi()); }

JSValue native_fixPath(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return new_string(ctx, fix_path(arg_str(ctx, argc, argv, 0))); }

JSValue native_windowState(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc > 0 && !JS_IsUndefined(argv[0])) I(ctx)->host.set_window_state(std::clamp(arg_int(ctx, argc, argv, 0), 0, 2));
    return JS_NewInt32(ctx, I(ctx)->host.window_state());
}

JSValue native_fullscreen(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc > 0 && !JS_IsUndefined(argv[0])) I(ctx)->host.set_fullscreen(arg_bool(ctx, argc, argv, 0));
    return JS_NewBool(ctx, I(ctx)->host.fullscreen());
}

JSValue native_windowLimits(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_window_limits(arg_int(ctx, argc, argv, 0), arg_int(ctx, argc, argv, 1), arg_int(ctx, argc, argv, 2), arg_int(ctx, argc, argv, 3));
    return JS_UNDEFINED;
}

JSValue native_windowRect(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc >= 4) {
        I(ctx)->host.set_window_rect(arg_rect(ctx, argc, argv, 0));
        return JS_UNDEFINED;
    }
    pui::gfx::Rect content, work;
    if (!I(ctx)->host.window_rect(content, work)) return JS_NULL;
    JSValue a = JS_NewArray(ctx);
    const int v[] = { content.x, content.y, content.w, content.h, work.x, work.y, work.w, work.h };
    for (uint32_t i = 0; i < 8; ++i) JS_SetPropertyUint32(ctx, a, i, JS_NewInt32(ctx, v[i]));
    return a;
}

JSValue native_caption(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_caption(arg_rect(ctx, argc, argv, 0));
    return JS_UNDEFINED;
}

JSValue pui_IsAvailable(JSContext* ctx, JSValueConst) { return JS_NewBool(ctx, I(ctx)->host.panels_ui_available()); }

JSValue pui_GetVariable(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::string value;
    if (!I(ctx)->host.panels_ui_variable(arg_str(ctx, argc, argv, 0), value)) return argc > 1 ? JS_DupValue(ctx, argv[1]) : new_string(ctx, "");
    return new_string(ctx, value);
}

JSValue pui_SetVariable(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_panels_ui_variable(arg_str(ctx, argc, argv, 0), arg_str(ctx, argc, argv, 1));
    return JS_UNDEFINED;
}

JSValue pui_RunAction(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return JS_NewBool(ctx, I(ctx)->host.panels_ui_action(arg_str(ctx, argc, argv, 0)));
}

JSValue pui_GetValue(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::string value;
    if (!I(ctx)->host.panels_ui_value(arg_str(ctx, argc, argv, 0), value)) return argc > 1 ? JS_DupValue(ctx, argv[1]) : new_string(ctx, "");
    return new_string(ctx, value);
}

JSValue pui_SetValue(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.set_panels_ui_value(arg_str(ctx, argc, argv, 0), arg_str(ctx, argc, argv, 1));
    return JS_UNDEFINED;
}

JSValue pui_Eval(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    std::string out;
    I(ctx)->host.panels_ui_eval(arg_str(ctx, argc, argv, 0), out);
    return new_string(ctx, out);
}

JSValue pui_PanelName(JSContext* ctx, JSValueConst) { return new_string(ctx, I(ctx)->host.panels_ui_panel_name()); }

std::string pui_panel_arg(JSContext* ctx, int argc, JSValueConst* argv) {
    std::string name = argc > 0 && !JS_IsUndefined(argv[0]) ? arg_str(ctx, argc, argv, 0) : std::string();
    return name.empty() ? I(ctx)->host.panels_ui_panel_name() : name;
}

JSValue pui_GetPanelRect(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Rect r;
    const std::string name = pui_panel_arg(ctx, argc, argv);
    if (name.empty() || !I(ctx)->host.panels_ui_panel_rect(name, r)) return JS_NULL;
    JSValue o = JS_NewObject(ctx);
    set_int(ctx, o, "X", r.x);
    set_int(ctx, o, "Y", r.y);
    set_int(ctx, o, "Width", r.w);
    set_int(ctx, o, "Height", r.h);
    return o;
}

template <int Verb>
JSValue pui_PanelAction(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string name = pui_panel_arg(ctx, argc, argv);
    if (name.empty()) return JS_FALSE;
    std::string action;
    if (Verb == 0) action = (argc > 1 && !JS_IsUndefined(argv[1]) && !JS_ToBool(ctx, argv[1]) ? "PANEL:HIDE:" : "PANEL:SHOW:") + name;
    if (Verb == 1) action = "PANEL:TOGGLE:" + name;
    if (Verb == 2) action = "PANEL:RESET:" + name;
    if (Verb == 3)
        action = "PANEL:MOVE:" + name + ":" + std::to_string(arg_int(ctx, argc, argv, 1)) + "," + std::to_string(arg_int(ctx, argc, argv, 2)) +
                 "," + std::to_string(arg_int(ctx, argc, argv, 3)) + "," + std::to_string(arg_int(ctx, argc, argv, 4));
    return JS_NewBool(ctx, I(ctx)->host.panels_ui_action(action));
}

const JSCFunctionListEntry kPanelsUiFuncs[] = {
    JS_CGETSET_DEF("IsAvailable", pui_IsAvailable, nullptr),
    JS_CGETSET_DEF("PanelName", pui_PanelName, nullptr),
    JS_CFUNC_DEF("GetVariable", 2, pui_GetVariable),
    JS_CFUNC_DEF("SetVariable", 2, pui_SetVariable),
    JS_CFUNC_DEF("RunAction", 1, pui_RunAction),
    JS_CFUNC_DEF("Eval", 1, pui_Eval),
    JS_CFUNC_DEF("GetValue", 2, pui_GetValue),
    JS_CFUNC_DEF("SetValue", 2, pui_SetValue),
    JS_CFUNC_DEF("GetPanelRect", 1, pui_GetPanelRect),
    JS_CFUNC_DEF("ShowPanel", 2, pui_PanelAction<0>),
    JS_CFUNC_DEF("TogglePanel", 1, pui_PanelAction<1>),
    JS_CFUNC_DEF("ResetPanel", 1, pui_PanelAction<2>),
    JS_CFUNC_DEF("MovePanel", 5, pui_PanelAction<3>),
};

JSValue native_selection(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const int mode = arg_int(ctx, argc, argv, 0);
    Tracks tracks;
    if (argc > 1 && handle_of(argv[1])) tracks.push_back(*handle_of(argv[1]));
    else if (argc > 1 && list_of(argv[1])) tracks = *list_of(argv[1]);
    I(ctx)->host.ui_selection(static_cast<JsHost::SelectionMode>(std::clamp(mode, 0, 3)), tracks);
    return JS_UNDEFINED;
}

JSValue fb_GetSelection(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    Tracks t = I(ctx)->host.get_ui_selection();
    return t.empty() ? JS_NULL : new_handle(ctx, t.front());
}

JSValue fb_GetSelections(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_list(ctx, I(ctx)->host.get_ui_selection()); }

JSValue native_proto(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const std::string kind = arg_str(ctx, argc, argv, 0);
    const JSClassID id = kind == "gr" ? g_grClass : kind == "handle" ? g_handleClass : kind == "list" ? g_listClass
                       : kind == "image" ? g_bitmapClass : kind == "info" ? g_infoClass : kind == "font" ? g_fontClass
                       : kind == "tf" ? g_tfClass : kind == "menu" ? g_menuClass : kind == "menus" ? g_menuManagerClass : 0;
    return id ? JS_GetClassProto(ctx, id) : JS_UNDEFINED;
}

JSValue native_missing(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string name = arg_str(ctx, argc, argv, 0) + "." + arg_str(ctx, argc, argv, 1);
    if (!e->recordMissing || e->missing.size() >= 100 || std::find(e->missing.begin(), e->missing.end(), name) != e->missing.end())
        return JS_UNDEFINED;
    e->missing.push_back(name);
    e->unreported.push_back(name);
    return JS_UNDEFINED;
}

JSValue native_defined(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string name = arg_str(ctx, argc, argv, 0) + "." + arg_str(ctx, argc, argv, 1);
    std::erase(e->missing, name);
    std::erase(e->unreported, name);
    return JS_UNDEFINED;
}

JSValue native_pushClip(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Graphics* g = argc > 0 ? graphics_of(argv[0]) : nullptr;
    if (!g || !g->canvas) return throw_api_error(ctx, "PushLayer: gr is no longer valid");
    g->canvas->push_clip(Rect{ arg_int(ctx, argc, argv, 1), arg_int(ctx, argc, argv, 2), arg_int(ctx, argc, argv, 3), arg_int(ctx, argc, argv, 4) });
    ++g->clips;
    return JS_UNDEFINED;
}

JSValue native_popClip(JSContext*, JSValueConst, int argc, JSValueConst* argv) {
    Graphics* g = argc > 0 ? graphics_of(argv[0]) : nullptr;
    if (g && g->canvas && g->clips > 0) {
        g->canvas->pop_clip();
        --g->clips;
    }
    return JS_UNDEFINED;
}

JSValue native_jsp3Path(JSContext* ctx, JSValueConst, int, JSValueConst*) { return new_string(ctx, I(ctx)->host.jsp3_path()); }

JSValue native_tooltip(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    I(ctx)->host.tooltip(arg_str(ctx, argc, argv, 0), arg_bool(ctx, argc, argv, 1), arg_int(ctx, argc, argv, 2));
    return JS_UNDEFINED;
}

const JSCFunctionListEntry kNativeFuncs[] = {
    JS_CFUNC_DEF("tooltip", 3, native_tooltip),
    JS_CFUNC_DEF("proto", 1, native_proto),
    JS_CFUNC_DEF("missing", 2, native_missing),
    JS_CFUNC_DEF("defined", 2, native_defined),
    JS_CFUNC_DEF("jsp3Path", 0, native_jsp3Path),
    JS_CFUNC_DEF("pushClip", 5, native_pushClip),
    JS_CFUNC_DEF("popClip", 1, native_popClip),
    JS_CFUNC_DEF("stat", 1, native_stat),
    JS_CFUNC_DEF("list", 1, native_list),
    JS_CFUNC_DEF("mkdir", 1, native_mkdir),
    JS_CFUNC_DEF("remove", 2, native_remove),
    JS_CFUNC_DEF("rename", 2, native_rename),
    JS_CFUNC_DEF("copy", 3, native_copy),
    JS_CFUNC_DEF("readText", 1, native_readText),
    JS_CFUNC_DEF("writeText", 3, native_writeText),
    JS_CFUNC_DEF("http", 4, native_http),
    JS_CFUNC_DEF("httpAsync", 4, native_httpAsync),
    JS_CFUNC_DEF("download", 2, native_download),
    JS_CFUNC_DEF("recycler", 2, native_recycler),
    JS_CFUNC_DEF("audioChunk", 2, native_audioChunk),
    JS_CFUNC_DEF("audioMeters", 1, native_audioMeters),
    JS_CFUNC_DEF("htmlDialog", 3, native_htmlDialog),
    JS_CFUNC_DEF("shellRun", 1, native_shellRun),
    JS_CFUNC_DEF("mapChinese", 2, native_mapChinese),
    JS_CFUNC_DEF("trash", 1, native_trash),
    JS_CFUNC_DEF("selectionType", 0, native_selectionType),
    JS_CFUNC_DEF("artStub", 1, native_artStub),
    JS_CFUNC_DEF("imagePath", 2, native_imagePath),
    JS_CFUNC_DEF("clipboard", 1, native_clipboard),
    JS_CFUNC_DEF("messageBox", 3, native_messageBox),
    JS_CFUNC_DEF("fixPath", 1, native_fixPath),
    JS_CFUNC_DEF("dpi", 0, native_dpi),
    JS_CFUNC_DEF("windowState", 1, native_windowState),
    JS_CFUNC_DEF("notify", 3, native_notify),
    JS_CFUNC_DEF("kind", 1, native_kind),
    JS_CFUNC_DEF("className", 1, native_className),
    JS_CFUNC_DEF("fullscreen", 1, native_fullscreen),
    JS_CFUNC_DEF("windowLimits", 4, native_windowLimits),
    JS_CFUNC_DEF("windowRect", 4, native_windowRect),
    JS_CFUNC_DEF("caption", 4, native_caption),
    JS_CFUNC_DEF("selection", 2, native_selection),
    JS_CFUNC_DEF("getSelection", 0, fb_GetSelection),
    JS_CFUNC_DEF("getSelections", 0, fb_GetSelections),
#ifdef _WIN32
    JS_PROP_STRING_DEF("os", "windows", 0),
#else
    JS_PROP_STRING_DEF("os", "mac", 0),
#endif
};

const char* const kPrelude = R"JS(
(function () {
    const native = __jsp;
    let text = '', active = false, maxWidth = 0;
    const show = () => native.tooltip(text, active, maxWidth);
    const tooltip = {
        TrackActivate: false, Width: 0, Height: 0,
        get Text() { return text; },
        set Text(v) { text = v === undefined || v === null ? '' : String(v); if (active) show(); },
        Activate() { active = true; show(); },
        Deactivate() { active = false; show(); },
        SetMaxWidth(w) { maxWidth = w | 0; if (active) show(); },
        TrackPosition() {}, GetDelayTime() { return 0; }, SetDelayTime() {}, SetFont() {},
    };
    window.CreateTooltip = function () { return tooltip; };
    Object.defineProperty(window, 'Tooltip', { get() { return tooltip; } });
    Object.defineProperty(window, 'DrawMode', { get: () => 0, set() {} });
    const profilerStart = new WeakMap();
    const Profiler = function FbProfiler(name) {
        if (!new.target) return new Profiler(name);
        this.Name = name === undefined ? '' : String(name);
        profilerStart.set(this, Date.now());
    };
    Object.defineProperty(Profiler.prototype, 'Time', { get() { return Date.now() - (profilerStart.get(this) || Date.now()); } });
    Profiler.prototype.Reset = function () { profilerStart.set(this, Date.now()); };
    Profiler.prototype.Print = function (msg) { console.log('FbProfiler (' + this.Name + '): ' + (msg ? msg + ' ' : '') + this.Time + ' ms'); };
    globalThis.FbProfiler = Profiler;
    fb.CreateProfiler = name => new Profiler(name);
    utils.GetPackageInfo = function (id) {
        id = String(id);
        if (!id || /[\\/]|\.\./.test(id)) return null;
        const sep = fb.ProfilePath.slice(-1);
        for (const owner of ['foo_js_panel', 'foo_spider_monkey_panel']) {
            const root = fb.ProfilePath + owner + sep + 'packages' + sep + id + sep;
            if (!utils.IsFile(root + 'package.json')) continue;
            let meta = {};
            try { meta = JSON.parse(utils.ReadTextFile(root + 'package.json')) || {}; } catch (e) {}
            return {
                Version: String(meta.version || ''),
                Directories: { Root: root, Assets: root + 'assets' + sep, Scripts: root + 'scripts' + sep,
                               Storage: fb.ProfilePath + owner + sep + 'package_data' + sep + id + sep },
            };
        }
        return null;
    };
    utils.GetPackagePath = function (id) {
        const info = utils.GetPackageInfo(id);
        if (!info) throw new Error('Package not found: ' + id);
        return info.Directories.Root;
    };
    class Headers {
        constructor(init) {
            this.map = new Map();
            if (init instanceof Headers) init.forEach((v, k) => this.set(k, v));
            else if (Array.isArray(init)) init.forEach(([k, v]) => this.append(k, v));
            else if (init) Object.keys(init).forEach(k => this.append(k, init[k]));
        }
        append(k, v) { k = String(k).toLowerCase(); this.map.set(k, this.map.has(k) ? this.map.get(k) + ', ' + v : String(v)); }
        set(k, v) { this.map.set(String(k).toLowerCase(), String(v)); }
        get(k) { k = String(k).toLowerCase(); return this.map.has(k) ? this.map.get(k) : null; }
        has(k) { return this.map.has(String(k).toLowerCase()); }
        delete(k) { this.map.delete(String(k).toLowerCase()); }
        forEach(fn, self) { this.map.forEach((v, k) => fn.call(self, v, k, this)); }
        entries() { return this.map.entries(); }
        [Symbol.iterator]() { return this.map.entries(); }
    }
    class Response {
        constructor(body, init) {
            init = init || {};
            this.body = body === undefined || body === null ? '' : String(body);
            this.status = init.status === undefined ? 200 : init.status | 0;
            this.statusText = init.statusText || '';
            this.headers = new Headers(init.headers);
            this.url = init.url || '';
            this.bodyUsed = false;
        }
        get ok() { return this.status >= 200 && this.status < 300; }
        text() {
            if (this.bodyUsed) return Promise.reject(new TypeError('Body has already been consumed'));
            this.bodyUsed = true;
            return Promise.resolve(this.body);
        }
        json() { return this.text().then(t => JSON.parse(t)); }
        clone() { return new Response(this.body, this); }
    }
    globalThis.Headers = Headers;
    globalThis.Response = Response;
    globalThis.fetch = function (input, init) {
        init = init || {};
        const url = String(input && input.url ? input.url : input), method = String(init.method || 'GET').toUpperCase();
        const headers = [];
        new Headers(init.headers).forEach((v, k) => headers.push(k + ': ' + v));
        const body = init.body === undefined || init.body === null ? undefined : String(init.body);
        return native.httpAsync(method, url, headers, body).then(r => {
            if (!r.status) throw new TypeError('fetch failed: ' + (r.error || url));
            return new Response(r.text, { status: r.status, statusText: r.error || '', url, headers: r.headers });
        });
    };
    let httpTask = 0;
    utils.HTTPRequestAsync = function (...a) {
        if (typeof a[1] !== 'string') a.shift();
        const [type, url, extra, post] = a, task = ++httpTask, headers = [];
        if (extra) {
            const s = String(extra);
            if (s[0] !== '{') headers.push('User-Agent: ' + s);
            else try { for (const [k, v] of Object.entries(JSON.parse(s))) headers.push(k + ': ' + v); } catch (e) {}
        }
        native.httpAsync(type === 1 ? 'POST' : 'GET', String(url), headers, type === 1 && post !== undefined ? String(post) : undefined).then(r => {
            if (typeof on_http_request_done !== 'function') return;
            const ok = !r.error && r.status > 0;
            on_http_request_done(task, ok, r.text, ok ? r.status : 0, JSON.stringify(r.headers));
        });
        return task;
    };
    native.inspect = value => {
        const seen = new Set();
        const show = (x, depth) => {
            if (x === null) return 'null';
            const t = typeof x;
            if (t === 'undefined') return 'undefined';
            if (t === 'string') return JSON.stringify(x);
            if (t === 'number' || t === 'boolean' || t === 'bigint') return String(x);
            if (t === 'symbol') return x.toString();
            if (t === 'function') return '[Function ' + (x.name || 'anonymous') + ']';
            if (seen.has(x)) return '[Circular]';
            if (x instanceof Error) return x.name + ': ' + x.message;
            if (x instanceof Promise) return 'Promise';
            const proto = Object.getPrototypeOf(x);
            const own = Object.keys(x);
            if (Array.isArray(x)) {
                if (depth >= 2) return '[Array(' + x.length + ')]';
                seen.add(x);
                const items = x.slice(0, 20).map(v => show(v, depth + 1));
                if (x.length > 20) items.push('\u2026 ' + (x.length - 20) + ' more');
                return '[' + items.join(', ') + ']';
            }
            if (own.length === 0 && proto && proto !== Object.prototype) {
                const getters = Object.entries(Object.getOwnPropertyDescriptors(proto)).filter(([k, d]) => d.get && /^[A-Z]/.test(k)).slice(0, 8);
                const name = native.className(x) || (proto.constructor && proto.constructor.name !== 'Object' ? proto.constructor.name : '') || 'object';
                const parts = [];
                for (const [k] of getters) {
                    try { const v = x[k]; parts.push(k + ': ' + (typeof v === 'object' && v !== null ? '{\u2026}' : show(v, 2))); } catch (e) {}
                }
                return name + ' {' + parts.join(', ') + '}';
            }
            if (depth >= 2) return '{\u2026}';
            seen.add(x);
            const entries = own.slice(0, 20).map(k => (/^[A-Za-z_$][\w$]*$/.test(k) ? k : JSON.stringify(k)) + ': ' + show(x[k], depth + 1));
            if (own.length > 20) entries.push('\u2026 ' + (own.length - 20) + ' more');
            return '{' + entries.join(', ') + '}';
        };
        return show(value, 0);
    };
    Object.defineProperty(window, 'DPI', { get: () => __jsp.dpi() });
    utils.CreateFolder = path => { native.mkdir(String(path)); return utils.IsDirectory(path); };
    utils.RenamePath = (from, to) => !!native.rename(String(from), String(to));
    utils.GetClipboardText = () => native.clipboard();
    utils.SetClipboardText = text => native.clipboard(String(text));
    utils.MapString = function (text, lcid, flags) {
        let s = String(text);
        const shift = (from, to, delta) => s = s.replace(/./gsu, c => {
            const p = c.codePointAt(0);
            return p >= from && p <= to ? String.fromCodePoint(p + delta) : c;
        });
        if (flags & 0x100) s = s.toLowerCase();
        if (flags & 0x200) s = s.toUpperCase();
        if (flags & 0x100000) shift(0x30A1, 0x30F6, -0x60);
        if (flags & 0x200000) shift(0x3041, 0x3096, 0x60);
        if (flags & 0x400000) { shift(0xFF01, 0xFF5E, -0xFEE0); s = s.replace(/\u3000/g, ' '); }
        if (flags & 0x800000) { shift(0x21, 0x7E, 0xFEE0); s = s.replace(/ /g, '\u3000'); }
        if (flags & 0x2000000) s = native.mapChinese(s, false);
        if (flags & 0x4000000) s = native.mapChinese(s, true);
        return s;
    };
})();
(function () {
    const native = __jsp;
    const pack = (v, items, depth) => {
        if (depth > 32) return null;
        if (v && typeof v === 'object') {
            if (native.kind(v)) {
                items.push(v);
                return { __jspItem: items.length - 1 };
            }
            if (Array.isArray(v)) return v.map(e => pack(e, items, depth + 1));
            const o = {};
            for (const k of Object.keys(v)) o[k] = pack(v[k], items, depth + 1);
            return o;
        }
        return v;
    };
    const unpack = (v, items) => {
        if (v && typeof v === 'object') {
            if (typeof v.__jspItem === 'number' && Object.keys(v).length === 1) return items[v.__jspItem];
            if (Array.isArray(v)) return v.map(e => unpack(e, items));
            for (const k of Object.keys(v)) v[k] = unpack(v[k], items);
        }
        return v;
    };
    window.NotifyOthers = function (name, info) {
        const items = [];
        const packed = pack(info, items, 0);
        let json = '';
        try { json = packed === undefined ? '' : JSON.stringify(packed); } catch (e) { json = ''; }
        native.notify(String(name), json === undefined ? '' : json, items);
    };
    native.unpack = unpack;
})();
(function () {
    const wrap = (set) => (fn, delay, ...args) => {
        if (typeof fn !== 'function') { const code = String(fn); fn = () => (0, eval)(code); }
        return set(args.length ? () => fn.apply(globalThis, args) : fn, delay | 0);
    };
    globalThis.setTimeout = wrap((f, d) => window.SetTimeout(f, d));
    globalThis.setInterval = wrap((f, d) => window.SetInterval(f, d));
    globalThis.clearTimeout = id => window.ClearTimeout(id);
    globalThis.clearInterval = id => window.ClearInterval(id);
    window.CreateThemeManager = function (classList) {
        return {
            part: 0, state: 0,
            SetPartAndStateID(p, s) { this.part = p; this.state = s; },
            SetPartAndStateId(p, s) { this.part = p; this.state = s; },
            IsThemePartDefined: () => true,
            GetThemeColour: () => 0xff000000,
            DrawThemeBackground(gr, x, y, w, h) {
                if (!/treeview/i.test(String(classList)) || this.part !== 2) return;
                const s = Math.max(4, Math.min(w, h) * 0.45), cx = x + w / 2, cy = y + h / 2;
                const pts = this.state === 2 ? [cx - s / 2, cy - s / 4, cx + s / 2, cy - s / 4, cx, cy + s / 3]
                                             : [cx - s / 4, cy - s / 2, cx + s / 3, cy, cx - s / 4, cy + s / 2];
                gr.FillPolygon(0xff808080, 0, pts);
            },
        };
    };
    utils.ShowHtmlDialog = function (id, code, options) {
        let html = String(code), base = '';
        if (/^file:\/\//i.test(html)) {
            const path = decodeURIComponent(html.replace(/^file:\/\/\/?/i, __jsp.os === 'windows' ? '' : '/'));
            html = utils.ReadTextFile(path);
            base = path.replace(/[\\/][^\\/]*$/, '');
        }
        if (__jsp.htmlDialog(html, base, options || {})) return;
        const data = (options && options.data) || [];
        const callback = data.find(d => typeof d === 'function');
        const plain = s => String(s === undefined || s === null ? '' : s).replace(/<br\s*\/?>/gi, '\n').replace(/<[^>]*>/g, '')
            .replace(/&nbsp;/g, ' ').replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&amp;/g, '&');
        const title = plain(data[0]) || 'JS Panel', text = plain(data[1]);
        if (/input_container|radio_container/.test(html)) {
            console.log('ShowHtmlDialog: "' + title + '" is an HTML form, which JS Panel can\'t show; answered Cancel');
            if (callback) callback('cancel', false);
            return;
        }
        if (/btn_later/.test(html)) {
            const r = __jsp.messageBox(text, title, 1);
            if (callback) r === 1 ? callback('ok', data[5]) : callback('never', null);
            return;
        }
        if (/btn_cancel/.test(html)) {
            const r = __jsp.messageBox(text, title, 4);
            if (callback) callback('ok', r === 6);
            return;
        }
        __jsp.messageBox(text, title, 0);
        if (callback) callback('ok', true);
    };
    globalThis.FbTitleFormat = function (expr) { return fb.TitleFormat(expr); };
    fb.AcquireUiSelectionHolder = function () {
        return {
            SetSelection(handles) { __jsp.selection(0, handles); },
            SetPlaylistSelectionTracking() { __jsp.selection(1); },
            SetPlaylistTracking() { __jsp.selection(2); },
            Dispose() { __jsp.selection(3); },
        };
    };
    fb.GetSelection = () => __jsp.getSelection();
    fb.GetSelections = () => __jsp.getSelections();
    if (typeof globalThis.Intl === 'undefined') {
        const months = ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December'];
        const two = n => (n < 10 ? '0' : '') + n;
        const DateTimeFormat = function (locale, options) {
            if (!(this instanceof DateTimeFormat)) return new DateTimeFormat(locale, options);
            const o = options || { year: 'numeric', month: 'numeric', day: 'numeric' };
            this.format = date => {
                const d = date === undefined ? new Date() : new Date(date);
                const parts = [];
                if (o.day) parts.push(o.day === '2-digit' ? two(d.getDate()) : String(d.getDate()));
                if (o.month) parts.push(o.month === 'long' ? months[d.getMonth()] : o.month === 'short' ? months[d.getMonth()].slice(0, 3)
                                       : o.month === '2-digit' ? two(d.getMonth() + 1) : String(d.getMonth() + 1));
                if (o.year) parts.push(o.year === '2-digit' ? two(d.getFullYear() % 100) : String(d.getFullYear()));
                return parts.join(o.month === 'long' || o.month === 'short' ? ' ' : '/');
            };
            this.resolvedOptions = () => ({ locale: locale || 'en-GB', ...o });
        };
        const NumberFormat = function (locale, options) {
            if (!(this instanceof NumberFormat)) return new NumberFormat(locale, options);
            const o = options || {};
            this.format = n => {
                const digits = o.maximumFractionDigits !== undefined ? o.maximumFractionDigits : 3;
                const [int, frac] = Number(n).toFixed(digits).replace(/(\.\d*?)0+$/, '$1').replace(/\.$/, '').split('.');
                return int.replace(/\B(?=(\d{3})+(?!\d))/g, ',') + (frac ? '.' + frac : '');
            };
        };
        const Collator = function (locale, options) {
            if (!(this instanceof Collator)) return new Collator(locale, options);
            const numeric = !!(options && options.numeric);
            const split = s => String(s).toLowerCase().match(numeric ? /\d+|\D+/g : /[\s\S]+/g) || [];
            this.compare = (a, b) => {
                const x = split(a), y = split(b);
                for (let i = 0; i < Math.min(x.length, y.length); i++) {
                    if (x[i] === y[i]) continue;
                    const nx = numeric && /^\d/.test(x[i]) && /^\d/.test(y[i]);
                    return nx ? Number(x[i]) - Number(y[i]) : x[i] < y[i] ? -1 : 1;
                }
                return x.length - y.length;
            };
        };
        for (const C of [DateTimeFormat, NumberFormat, Collator]) C.supportedLocalesOf = locales => [].concat(locales || []).map(String);
        globalThis.Intl = { DateTimeFormat, NumberFormat, Collator };
    }
    globalThis.FbMetadbHandleList = function (from) {
        const list = fb.CreateHandleList();
        if (from === undefined || from === null) return list;
        if (Array.isArray(from)) from.forEach(h => list.Add(h));
        else if (typeof from.Count === 'number') list.AddRange(from);
        else list.Add(from);
        return list;
    };
})();
(function () {
    const native = __jsp;
    const fail = (message, number) => { const e = new Error(message); e.number = number; throw e; };
    const sep = p => Math.max(p.lastIndexOf('\\'), p.lastIndexOf('/'));
    const fileName = p => { p = String(p).replace(/[\\/]+$/, ''); return p.slice(sep(p) + 1); };
    const parentName = p => { p = String(p).replace(/[\\/]+$/, ''); const i = sep(p); return i < 0 ? '' : p.slice(0, i); };
    const extName = p => { const n = fileName(p), i = n.lastIndexOf('.'); return i > 0 ? n.slice(i + 1) : ''; };
    const baseName = p => { const n = fileName(p), i = n.lastIndexOf('.'); return i > 0 ? n.slice(0, i) : n; };
    const joinPath = (a, b) => { a = String(a); return a === '' || /[\\/]$/.test(a) ? a + b : a + (native.os === 'windows' ? '\\' : '/') + b; };
    const collection = items => { const c = items.slice(); c.Count = c.length; c.Item = i => c[i]; return c; };
    const hasWildcard = p => /[*?]/.test(fileName(p));
    const matches = (path, wantDir) => {
        if (!hasWildcard(path)) { const st = native.stat(path); return st && st.dir === wantDir ? [path] : []; }
        const dir = parentName(path), re = new RegExp('^' + fileName(path).replace(/[.+^${}()|[\]\\]/g, '\\$&').replace(/\*/g, '.*').replace(/\?/g, '.') + '$', 'i');
        return native.list(dir).filter(e => e.dir === wantDir && re.test(e.name)).map(e => joinPath(dir, e.name));
    };

    class FsoFile {
        constructor(path, st) { this.Path = String(path); this.Name = fileName(path); this.Size = st.size; this.DateLastModified = new Date(st.mtime);
                                this.DateLastAccessed = new Date(st.mtime); this.DateCreated = new Date(st.mtime); this.Type = extName(path).toUpperCase() + ' File'; }
        get ParentFolder() { return fso.GetFolder(parentName(this.Path)); }
        OpenAsTextStream(mode) { return fso.OpenTextFile(this.Path, mode || 1, false); }
        Copy(to, overwrite) { fso.CopyFile(this.Path, to, overwrite); }
        Move(to) { fso.MoveFile(this.Path, to); }
        Delete() { fso.DeleteFile(this.Path); }
    }
    class FsoFolder {
        constructor(path) { this.Path = String(path).replace(/[\\/]+$/, '') || String(path); this.Name = fileName(path); }
        get Files() { return collection(native.list(this.Path).filter(e => !e.dir).map(e => new FsoFile(joinPath(this.Path, e.name), e))); }
        get SubFolders() { return collection(native.list(this.Path).filter(e => e.dir).map(e => new FsoFolder(joinPath(this.Path, e.name)))); }
        get Size() { return this.Files.reduce((n, f) => n + f.Size, 0); }
        get ParentFolder() { return new FsoFolder(parentName(this.Path)); }
        get IsRootFolder() { return parentName(this.Path) === ''; }
    }
    class TextStream {
        constructor(path, mode, text) { this.path = path; this.mode = mode; this.text = text || ''; this.pos = 0; this.Line = 1; }
        get AtEndOfStream() { return this.pos >= this.text.length; }
        ReadAll() { const r = this.text.slice(this.pos); this.pos = this.text.length; return r; }
        ReadLine() {
            let end = this.text.indexOf('\n', this.pos);
            if (end < 0) end = this.text.length;
            const line = this.text.slice(this.pos, end).replace(/\r$/, '');
            this.pos = end + 1;
            this.Line++;
            return line;
        }
        Read(n) { const r = this.text.slice(this.pos, this.pos + n); this.pos += r.length; return r; }
        SkipLine() { this.ReadLine(); }
        Write(t) { if (this.mode === 1) fail('Bad file mode', -2146828234); native.writeText(this.path, String(t), true); }
        WriteLine(t) { this.Write((t === undefined ? '' : t) + '\r\n'); }
        WriteBlankLines(n) { for (let i = 0; i < n; i++) this.WriteLine(); }
        Close() {}
    }
    const fso = {
        FileExists: p => { const st = native.stat(p); return !!st && !st.dir; },
        FolderExists: p => { const st = native.stat(p); return !!st && st.dir; },
        DriveExists: () => true,
        CreateFolder(p) { if (native.stat(p)) fail('File already exists', -2146828230); native.mkdir(p); return new FsoFolder(p); },
        DeleteFile(p) { const list = matches(p, false); if (!list.length) fail('File not found', -2146828235); list.forEach(f => native.remove(f, false)); },
        DeleteFolder(p) { const list = matches(p, true); if (!list.length) fail('Path not found', -2146828212); list.forEach(f => native.remove(f, true)); },
        MoveFile(a, b) { if (!native.rename(a, /[\\/]$/.test(b) ? joinPath(b, fileName(a)) : b)) fail('Permission denied', -2146828218); },
        MoveFolder(a, b) { this.MoveFile(a, b); },
        CopyFile(a, b, overwrite) { if (!native.copy(a, /[\\/]$/.test(b) ? joinPath(b, fileName(a)) : b, overwrite !== false)) fail('Permission denied', -2146828218); },
        CopyFolder(a, b, overwrite) { this.CopyFile(a, b, overwrite); },
        GetFile(p) { const st = native.stat(p); if (!st || st.dir) fail('File not found', -2146828235); return new FsoFile(p, st); },
        GetFolder(p) { const st = native.stat(p); if (!st || !st.dir) fail('Path not found', -2146828212); return new FsoFolder(p); },
        GetFileName: fileName,
        GetBaseName: baseName,
        GetExtensionName: extName,
        GetParentFolderName: parentName,
        GetAbsolutePathName: p => String(p),
        BuildPath: joinPath,
        GetSpecialFolder: () => new FsoFolder(fb.ProfilePath),
        GetTempName: () => 'rad' + Math.random().toString(16).slice(2, 7) + '.tmp',
        CreateTextFile(p, overwrite) {
            if (overwrite === false && native.stat(p)) fail('File already exists', -2146828230);
            native.writeText(p, '', false);
            return new TextStream(p, 2);
        },
        OpenTextFile(p, mode, create) {
            mode = mode || 1;
            const st = native.stat(p);
            if (!st && (mode === 1 || !create)) fail('File not found', -2146828235);
            if (mode === 1) return new TextStream(p, 1, native.readText(p));
            if (mode === 2 || !st) native.writeText(p, '', false);
            return new TextStream(p, mode);
        },
    };

    const registry = {
        'hklm\\software\\microsoft\\windows nt\\currentversion\\currentmajorversionnumber': 10,
        'hklm\\software\\microsoft\\windows nt\\currentversion\\currentminorversionnumber': 0,
        get 'hkcu\\control panel\\desktop\\windowmetrics\\applieddpi'() { return __jsp.dpi(); },
        'hkcu\\software\\microsoft\\windows\\currentversion\\themes\\personalize\\appsuselighttheme': 0,
    };
    const shell = () => ({
        Run(command, style, wait) {
            const vbs = /^\s*cscript(?:\.exe)?\s+(?:\/\/\S+\s+)*"([^"]+\.vbs)"\s+"([^"]+)"\s+"([^"]+)"\s*$/i.exec(String(command));
            if (vbs && /XMLHTTP/i.test(native.readText(vbs[1])) && /SaveToFile/i.test(native.readText(vbs[1]))) {
                if (!native.stat(vbs[3])) native.download(vbs[2], vbs[3]);
                return 0;
            }
            if (!native.shellRun(String(command))) console.log('WScript.Shell.Run: can\'t run ' + command);
            return 0;
        },
        Exec(command) { this.Run(command); return { Status: 1, ExitCode: 0, StdOut: { ReadAll: () => '', AtEndOfStream: true } }; },
        RegRead(key) {
            const k = String(key).toLowerCase().replace(/^hkey_local_machine/, 'hklm').replace(/^hkey_current_user/, 'hkcu');
            if (k in registry) return registry[k];
            fail('Unable to open registry key "' + key + '" for reading.', -2147024894);
        },
        RegWrite() {},
        Popup(text, seconds, title, type) { return native.messageBox(String(text), title === undefined ? 'Windows Script Host' : String(title), type | 0); },
        ExpandEnvironmentStrings: s => String(s).replace(/%APPDATA%/ig, parentName(fb.ProfilePath)),
        SpecialFolders: () => '',
        CreateShortcut() { fail('CreateShortcut is not available in JS Panel', -2146827859); },
    });

    class Http {
        constructor() { this.readyState = 0; this.status = 0; this.statusText = ''; this.responseText = ''; this.onreadystatechange = null; this.headers = []; }
        open(method, url, async) { this.method = String(method); this.url = String(url); this.async = async !== false; this.headers = []; this.aborted = false; this.readyState = 1; }
        setRequestHeader(k, v) { this.headers.push(k + ': ' + v); }
        send(body) {
            const finish = r => {
                if (this.aborted) return;
                this.status = r.status;
                this.statusText = r.error || (r.status >= 200 && r.status < 300 ? 'OK' : '');
                this.responseText = r.text;
                this.responseHeaders = r.headers || {};
                this.readyState = 4;
                if (typeof this.onreadystatechange === 'function') this.onreadystatechange();
            };
            this.readyState = 2;
            if (this.async) native.httpAsync(this.method, this.url, this.headers, body).then(finish);
            else finish(native.http(this.method, this.url, this.headers, body));
        }
        abort() { this.aborted = true; this.readyState = 0; }
        getResponseHeader(name) { const v = (this.responseHeaders || {})[String(name).toLowerCase()]; return v === undefined ? '' : v; }
        getAllResponseHeaders() { return Object.entries(this.responseHeaders || {}).map(([k, v]) => k + ': ' + v + '\r\n').join(''); }
        GetResponseHeader(name) { return this.getResponseHeader(name); }
        GetAllResponseHeaders() { return this.getAllResponseHeaders(); }
        Open(m, u, a) { this.open(m, u, a === true); }
        Send(b) { this.send(b); }
        SetRequestHeader(k, v) { this.setRequestHeader(k, v); }
        SetTimeouts() {}
        Option() {}
        WaitForResponse() { return this.readyState === 4; }
        Abort() { this.abort(); }
        get Status() { return this.status; }
        get StatusText() { return this.statusText; }
        get ResponseText() { return this.responseText; }
    }

    const voidTags = new Set(['AREA', 'BASE', 'BR', 'COL', 'EMBED', 'HR', 'IMG', 'INPUT', 'LINK', 'META', 'PARAM', 'SOURCE', 'TRACK', 'WBR']);
    const blockTags = ['P', 'DIV', 'UL', 'OL', 'DL', 'TABLE', 'H1', 'H2', 'H3', 'H4', 'H5', 'H6', 'SECTION', 'HEADER', 'FOOTER', 'BLOCKQUOTE', 'PRE', 'FORM', 'HR'];
    const implicitClose = { LI: ['LI', 'P'], DT: ['DT', 'DD', 'P'], DD: ['DT', 'DD', 'P'], TR: ['TR', 'TD', 'TH'], TD: ['TD', 'TH'], TH: ['TD', 'TH'], OPTION: ['OPTION'] };
    for (const t of blockTags) implicitClose[t] = [...(implicitClose[t] || []), 'P'];
    const entities = { amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", nbsp: '\u00a0' };
    const charRef = e => {
        const n = e[0] === 'x' || e[0] === 'X' ? parseInt(e.slice(1), 16) : parseInt(e, 10);
        return n > 0 && n <= 0x10ffff && (n < 0xd800 || n > 0xdfff) ? String.fromCodePoint(n) : null;
    };
    const decode = t => t.replace(/&(#x[0-9a-f]+|#\d+|[a-z]+);/gi, (m, e) => e[0] === '#' ? charRef(e.slice(1)) ?? m : entities[e.toLowerCase()] ?? m);
    const serialize = t => t.replace(/&#(x[0-9a-f]+|\d+);/gi, (m, e) => {
        const c = charRef(e);
        return c === null || '&<>"\u00a0'.includes(c) ? m : c;
    });
    const tagRe = /<!--[\s\S]*?-->|<![^>]*>|<\?[^>]*>|<(\/?)([a-zA-Z][^\s\/>]*)((?:\s*[^\s=\/>]+(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>]+))?)*)\s*(\/?)>/g;
    const attrRe = /([^\s=\/>]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g;
    class HtmlElement {
        constructor(tag) { this.tagName = this.nodeName = tag.toUpperCase(); this.attrs = {}; this.children = []; this.parentNode = null; this.src_ = ''; this.a_ = 0; this.b_ = 0; this.style = {}; }
        get childNodes() { return this.children; }
        get firstChild() { return this.children[0] || null; }
        get className() { return this.attrs['class'] || ''; }
        get id() { return this.attrs.id || ''; }
        get title() { return this.attrs.title || ''; }
        get src() { return this.attrs.src || ''; }
        get href() { const h = this.attrs.href || ''; return h[0] === '/' && h[1] !== '/' ? 'about:' + h : h; }
        getAttribute(n) { const v = this.attrs[String(n).toLowerCase()]; return v === undefined ? null : v; }
        setAttribute(n, v) { this.attrs[String(n).toLowerCase()] = String(v); }
        get innerHTML() { return serialize(this.src_.slice(this.a_, this.b_)); }
        set innerHTML(html) {
            html = String(html);
            this.children = []; this.src_ = html; this.a_ = 0; this.b_ = html.length;
            const stack = [this];
            const raw = /^(SCRIPT|STYLE|TEXTAREA|TITLE)$/;
            tagRe.lastIndex = 0;
            let m;
            while ((m = tagRe.exec(html))) {
                if (!m[2]) continue;
                const tag = m[2].toUpperCase();
                if (m[1]) {
                    const i = stack.map(e => e.tagName).lastIndexOf(tag);
                    if (i < 1) continue;
                    while (stack.length > i) stack.pop().b_ = m.index;
                    continue;
                }
                for (let top = stack[stack.length - 1]; stack.length > 1 && implicitClose[tag]?.includes(top.tagName); top = stack[stack.length - 1])
                    stack.pop().b_ = m.index;
                const el = new HtmlElement(tag);
                el.src_ = html; el.a_ = el.b_ = tagRe.lastIndex;
                attrRe.lastIndex = 0;
                let a;
                while ((a = attrRe.exec(m[3]))) el.attrs[a[1].toLowerCase()] = decode(a[2] ?? a[3] ?? a[4] ?? '');
                const parent = stack[stack.length - 1];
                el.parentNode = parent;
                parent.children.push(el);
                if (raw.test(tag)) {
                    const end = html.toLowerCase().indexOf('</' + tag.toLowerCase(), tagRe.lastIndex);
                    el.b_ = end < 0 ? html.length : end;
                    if (end >= 0) tagRe.lastIndex = end;
                    continue;
                }
                if (!m[4] && !voidTags.has(tag)) stack.push(el);
            }
            while (stack.length > 1) stack.pop().b_ = html.length;
        }
        get innerText() {
            return decode(this.innerHTML.replace(/<(script|style)\b[\s\S]*?<\/\1\s*>/gi, '').replace(/<br\s*\/?>/gi, '\n')
                .replace(/<\/(p|div|li|h[1-6]|tr|dt|dd)\s*>/gi, '\n').replace(/<[^>]*>/g, '')).replace(/[ \t\r\f]+/g, ' ').replace(/ *\n */g, '\n');
        }
        set innerText(t) { this.innerHTML = String(t).replace(/&/g, '&amp;').replace(/</g, '&lt;'); }
        get textContent() { return this.innerText; }
        set textContent(t) { this.innerText = t; }
        get outerHTML() {
            if (!this.parentNode) return this.innerHTML;
            const end = this.src_.startsWith('</', this.b_) ? this.src_.indexOf('>', this.b_) + 1 : this.b_;
            return serialize(this.src_.slice(this.src_.lastIndexOf('<', this.a_ - 1), end || this.b_));
        }
        getElementsByTagName(name) {
            const want = String(name).toUpperCase(), out = [];
            const walk = e => { for (const c of e.children) { if (want === '*' || c.tagName === want) out.push(c); walk(c); } };
            walk(this);
            return out;
        }
        getElementsByClassName(name) {
            const want = String(name).split(/\s+/).filter(Boolean);
            return this.getElementsByTagName('*').filter(e => want.every(w => e.className.split(/\s+/).includes(w)));
        }
        getElementById(id) { return this.getElementsByTagName('*').find(e => e.id === id) || null; }
        appendChild(c) { this.children.push(c); c.parentNode = this; return c; }
    }
    const htmlDocument = () => {
        const body = new HtmlElement('body');
        let buffer = '';
        return {
            parentWindow: { clipboardData: clipboard }, body, documentElement: body,
            open() { buffer = ''; body.innerHTML = ''; },
            write(...t) { buffer += t.join(''); body.innerHTML = buffer; },
            close() {},
            createElement: tag => new HtmlElement(String(tag)),
            getElementsByTagName: name => body.getElementsByTagName(name),
            getElementsByClassName: name => body.getElementsByClassName(name),
            getElementById: id => body.getElementById(id),
        };
    };

    const clipboard = { getData: () => native.clipboard(), setData: (format, text) => native.clipboard(String(text)), clearData: () => native.clipboard('') };
    const inert = () => {
        const p = new Proxy(function () {}, {
            get: (t, k) => (k === Symbol.toPrimitive ? () => '' : k === 'toString' || k === 'valueOf' ? () => '' : p),
            apply: () => p,
            set: () => true,
        });
        return p;
    };
    const vbEval = code => {
        const src = String(code);
        let i = 0;
        const unsupported = () => fail('ScriptControl (VBScript) is not available in JS Panel', -2146827859);
        const space = () => { while (i < src.length && /\s/.test(src[i])) ++i; };
        const value = () => {
            space();
            if (src[i] === '"') {
                let out = '';
                for (++i; i < src.length; ++i) {
                    if (src[i] !== '"') out += src[i];
                    else if (src[i + 1] === '"') { out += '"'; ++i; }
                    else { ++i; return out; }
                }
                return unsupported();
            }
            const num = /^-?\d+(\.\d+)?/.exec(src.slice(i));
            if (num) { i += num[0].length; return +num[0]; }
            const chr = /^chr\s*\(\s*(\d+)\s*\)/i.exec(src.slice(i));
            if (chr) { i += chr[0].length; return String.fromCharCode(+chr[1]); }
            return unsupported();
        };
        const expr = () => {
            let v = value();
            for (space(); src[i] === '+' || src[i] === '&'; space()) {
                const op = src[i++], r = value();
                v = op === '&' || typeof v === 'string' || typeof r === 'string' ? String(v) + String(r) : v + r;
            }
            return v;
        };
        const call = /^\s*(msgbox|inputbox)\s*\(/i.exec(src);
        if (!call) return unsupported();
        i = call[0].length;
        const args = [];
        for (space(); src[i] !== ')'; space()) {
            args.push(expr());
            space();
            if (src[i] === ',') ++i;
            else if (src[i] !== ')') return unsupported();
        }
        const text = String(args[0] === undefined ? '' : args[0]).replace(/\r\n?/g, '\n');
        if (call[1].toLowerCase() === 'msgbox') return native.messageBox(text, String(args[2] === undefined ? '' : args[2]), args[1] | 0);
        try {
            return utils.InputBox(window.ID, text, String(args[1] === undefined ? '' : args[1]), String(args[2] === undefined ? '' : args[2]), true);
        } catch (e) {
            return '';
        }
    };
    const audioWizard = () => {
        let refresh = 33, chunk = 0.05, last = 0, meters = null, rawChunk = 0.05;
        const read = () => {
            const now = Date.now();
            if (!meters || now - last >= refresh) {
                meters = native.audioMeters(chunk);
                last = now;
            }
            return meters;
        };
        const db = key => { const m = read(); return m ? m[key] : -100; };
        const start = (r, c) => {
            refresh = Math.min(1000, Math.max(10, r | 0 || 33));
            chunk = Math.min(1000, Math.max(10, c | 0 || 50)) / 1000;
            meters = null;
        };
        const known = {
            GetWaveformDataInfo: () => JSON.stringify({ metricsPerChannel: 5 }), GetWaveformTrackCount: () => 0, GetWaveformData: () => [],
            GetPhysicalFilePath: () => '', FullTrackProcessing: false, PeakmeterOffset: 0,
            StartPeakmeterMonitoring: start, StartRealTimeMonitoring: start,
            StartRawAudioMonitoring: (r, c) => { rawChunk = Math.min(1000, Math.max(10, c | 0 || 50)) / 1000; },
            SetMonitoringRefreshRate: r => { refresh = Math.min(1000, Math.max(10, r | 0 || 33)); },
        };
        const live = {
            LeftRMS: () => db('leftRms'), RightRMS: () => db('rightRms'), RMS: () => db('rms'),
            LeftSamplePeak: () => db('leftPeak'), RightSamplePeak: () => db('rightPeak'),
            SamplePeak: () => Math.max(db('leftPeak'), db('rightPeak')), TruePeak: () => Math.max(db('leftPeak'), db('rightPeak')),
            MomentaryLUFS: () => db('momentary'), ShortTermLUFS: () => db('shortTerm'),
            PSR: () => { const m = read(); return m && m.shortTerm > -100 ? Math.max(m.leftPeak, m.rightPeak) - m.shortTerm : 0; },
            PhaseCorrelation: () => { const m = read(); return m ? m.correlation : 0; },
            RawAudioData: () => { const c = native.audioChunk(rawChunk, -rawChunk); return c ? c.Data : []; },
        };
        const o = new Proxy({}, {
            get: (t, k) => {
                if (typeof k !== 'string') return undefined;
                if (k in known) return known[k];
                if (k in live) return live[k]();
                const adjusted = /^PeakmeterAdjusted(Left|Right)(RMS|SamplePeak)$/.exec(k);
                if (adjusted) return db(adjusted[1].toLowerCase() + (adjusted[2] === 'RMS' ? 'Rms' : 'Peak')) + (+known.PeakmeterOffset || 0);
                return /^(Start|Stop|Set)/.test(k) ? () => {} : /^Peakmeter/.test(k) ? -100 : 0;
            },
            set: (t, k, v) => { if (k in known) known[k] = v; return true; },
        });
        return o;
    };
    let frameStyle = 0;
    const setFrameStyle = v => {
        frameStyle = v | 0;
        if (typeof panelsui !== 'undefined' && panelsui.IsAvailable)
            panelsui.RunAction(frameStyle >= 2 ? 'WINDOWSTYLE:hidetitlebar' : 'WINDOWSTYLE:showtitlebar');
    };
    const uiWizard = () => {
        const lim = { min: false, max: false, MinWidth: 0, MinHeight: 0, MaxWidth: 0, MaxHeight: 0 };
        const apply = () => native.windowLimits(lim.min ? lim.MinWidth : 0, lim.min ? lim.MinHeight : 0, lim.max ? lim.MaxWidth : 0, lim.max ? lim.MaxHeight : 0);
        const rect = () => native.windowRect() || [0, 0, window.Width, window.Height, 0, 0, window.Width, window.Height];
        const place = (x, y, w, h) => native.windowRect(Math.round(x), Math.round(y), w | 0, h | 0);
        const o = {
            get FrameStyle() { return frameStyle; },
            set FrameStyle(v) { setFrameStyle(v); },
            MoveStyle: 0, DisableWindowSizing: false, DisableWindowMaximizing: false, DisableSizing: false, WindowBgColor: 0,
            DisplayResolutionMode: '', DisplayResolution: '', DisplayResolutionMultiMonitors: '', DisplayDPI: 96,
            get WindowState() { return native.fullscreen() ? 2 : native.windowState() === 2 ? 1 : 0; },
            set WindowState(v) {
                v |= 0;
                native.fullscreen(v === 2);
                if (v !== 2) native.windowState(v === 1 ? 2 : 0);
            },
            get WindowX() { return rect()[0]; },
            get WindowY() { return rect()[1]; },
            get WindowWidth() { return rect()[2]; },
            get WindowHeight() { return rect()[3]; },
            get WindowMinSize() { return lim.min; },
            set WindowMinSize(v) { lim.min = !!v; apply(); },
            get WindowMaxSize() { return lim.max; },
            set WindowMaxSize(v) { lim.max = !!v; apply(); },
            SetWindowSizeLimits(a, b, c, d) { Object.assign(lim, { MinWidth: a | 0, MinHeight: b | 0, MaxWidth: c | 0, MaxHeight: d | 0 }); apply(); },
            SetWindowSize(w, h) { const r = rect(); place(r[0], r[1], w, h); },
            SetWindowPosition(x, y) { const r = rect(); place(x, y, r[2], r[3]); },
            SetWindowPositionInGrid(where) {
                const r = rect(), s = String(where).toLowerCase();
                const x = /left/.test(s) ? r[4] : /right/.test(s) ? r[4] + r[6] - r[2] : r[4] + (r[6] - r[2]) / 2;
                const y = /top/.test(s) ? r[5] : /bottom/.test(s) ? r[5] + r[7] - r[3] : r[5] + (r[7] - r[3]) / 2;
                place(x, y, r[2], r[3]);
            },
            SetCaptionAreaSize(x, y, w, h) { native.caption(x | 0, y | 0, w | 0, h | 0); },
            WindowMinimize() { native.windowState(1); },
            ToggleMaximize() { native.windowState(native.windowState() === 2 ? 0 : 2); },
            ExitMaximize() { if (native.windowState() === 2) native.windowState(0); },
            ToggleFullscreen() { native.fullscreen(!native.fullscreen()); },
            ExitFullscreen() { native.fullscreen(false); },
        };
        for (const k of ['MinWidth', 'MinHeight', 'MaxWidth', 'MaxHeight'])
            Object.defineProperty(o, 'Window' + k, { enumerable: true, get: () => lim[k], set: v => { lim[k] = v | 0; apply(); } });
        return o;
    };
    const uiHacks = () => {
        const limits = { min: { Enabled: false, Width: 0, Height: 0 }, max: { Enabled: false, Width: 0, Height: 0 } };
        const apply = () => native.windowLimits(limits.min.Enabled ? limits.min.Width : 0, limits.min.Enabled ? limits.min.Height : 0,
                                                limits.max.Enabled ? limits.max.Width : 0, limits.max.Enabled ? limits.max.Height : 0);
        const size = which => {
            const o = {};
            for (const k of ['Enabled', 'Width', 'Height'])
                Object.defineProperty(o, k, { enumerable: true, get: () => limits[which][k], set: v => { limits[which][k] = k === 'Enabled' ? !!v : v | 0; apply(); } });
            return o;
        };
        return {
            get FrameStyle() { return frameStyle; },
            set FrameStyle(v) { setFrameStyle(v); },
            DisableSizing: false, MoveStyle: 0, BlockMaximize: false,
            Aero: { Effect: 0, Left: 0, Top: 0, Right: 0, Bottom: 0 },
            MinSize: size('min'), MaxSize: size('max'),
            get MainWindowState() { return native.windowState(); },
            set MainWindowState(v) { native.windowState(v | 0); },
            get FullScreen() { return native.fullscreen(); },
            set FullScreen(v) { native.fullscreen(!!v); },
            SetPseudoCaption(x, y, w, h) { native.caption(x | 0, y | 0, w | 0, h | 0); }, EnableSizing() {},
            ToggleFullscreen() { native.fullscreen(!native.fullscreen()); },
        };
    };
    const factories = {
        'scripting.filesystemobject': () => fso,
        'wscript.shell': shell,
        'microsoft.xmlhttp': () => new Http(),
        'msxml2.xmlhttp': () => new Http(),
        'msxml2.xmlhttp.6.0': () => new Http(),
        'msxml2.serverxmlhttp': () => new Http(),
        'msxml2.serverxmlhttp.6.0': () => new Http(),
        'winhttp.winhttprequest.5.1': () => new Http(),
        'htmlfile': htmlDocument,
        'uihacks': uiHacks,
        'eslyric': inert,
        'audiowizard': audioWizard,
        'uiwizard': uiWizard,
        'shell.application': () => ({
            BrowseForFolder: () => null, ShellExecute: (f, a) => native.shellRun(String(f) + (a ? ' ' + a : '')),
            NameSpace: id => id === 10 ? { MoveHere(path) { if (!native.trash(String(path))) fail('Could not move ' + path + ' to the recycle bin', -2147024891); } } : null,
        }),
        'scriptcontrol': () => ({ Language: '', AddCode() {}, Eval: vbEval,
                                  Run() { fail('ScriptControl (VBScript) is not available in JS Panel', -2146827859); } }),
    };
    globalThis.ActiveXObject = function (progId) {
        const make = factories[String(progId).toLowerCase()];
        if (!make) fail('Automation server can\'t create object (' + progId + ')', -2146827859);
        return make();
    };
    fb.GetSelectionType = () => native.selectionType();
    const heights = new WeakMap();
    let measurer = null;
    Object.defineProperty(native.proto('font'), 'Height', {
        get() {
            if (!heights.has(this)) {
                measurer = measurer || gdi.CreateImage(1, 1).GetGraphics();
                heights.set(this, measurer.CalcTextHeight('Ag', this));
            }
            return heights.get(this);
        },
        configurable: true,
    });
    plman.FindPlaylist = name => {
        for (let i = 0; i < plman.PlaylistCount; ++i) if (plman.GetPlaylistName(i) === name) return i;
        return -1;
    };
    const menu = cmd => () => fb.RunMainMenuCommand(cmd);
    Object.assign(fb, {
        AddDirectory: menu('File/Add folder...'), AddFiles: menu('File/Add files...'), LoadPlaylist: menu('File/Load playlist...'),
        SavePlaylist: menu('File/Save playlist...'), ShowConsole: menu('View/Console'), ShowPreferences: menu('File/Preferences'),
        ClearPlaylist: menu('Edit/Clear'),
    });
    const ident = /^[A-Za-z_$][\w$]*$/;
    const classes = [['GdiGraphics', 'gr'], ['FbMetadbHandle', 'handle'], ['FbMetadbHandleList', 'list'], ['GdiBitmap', 'image'],
                     ['FbFileInfo', 'info'], ['GdiFont', 'font'], ['FbTitleFormat', 'tf'], ['MenuObject', 'menu'], ['MenuManager', 'menus']];
    const chain = function* (o) {
        for (let p = o; p && p !== Object.prototype && p !== Function.prototype; p = Object.getPrototypeOf(p)) yield p;
    };
    const memberNames = o => {
        const out = new Set();
        for (const p of chain(o))
            for (const n of Object.getOwnPropertyNames(p))
                if (ident.test(n) && n !== 'constructor' && !n.startsWith('__')) out.add(n);
        return [...out].sort();
    };
    native.complete = path => {
        let o = globalThis;
        for (const k of path ? String(path).split('.') : []) {
            if (o === null || o === undefined || !ident.test(k) || !(k in Object(o))) return [];
            o = o[k];
        }
        if (o === null || o === undefined) return [];
        if (o !== globalThis) return memberNames(Object(o));
        return Object.getOwnPropertyNames(globalThis).filter(n => ident.test(n) && !n.startsWith('__')).sort();
    };
    const params = f => {
        const src = Function.prototype.toString.call(f);
        const m = /\[native code\]/.test(src) ? null : /^[^(=]*\(([^)]*)\)/.exec(src) || /^\s*(?:async\s+)?([A-Za-z_$][\w$]*)\s*=>/.exec(src);
        const names = m ? m[1].split(',').map(s => s.trim().replace(/\s*=[\s\S]*$/, '')).filter(Boolean) : null;
        if (!names || names.some(n => !ident.test(n.replace(/^\.\.\./, ''))))
            return Array.from({ length: f.length }, (_, i) => 'arg' + i + '?: any');
        return names.map(n => n.startsWith('...') ? n + ': any[]' : n + '?: any');
    };
    const typeOf = v => typeof v === 'number' || typeof v === 'string' || typeof v === 'boolean' ? typeof v : 'any';
    const body = (o, indent, skip = []) => {
        const lines = [], seen = new Set(skip);
        for (const p of chain(o))
            for (const n of Object.getOwnPropertyNames(p)) {
                if (seen.has(n) || !ident.test(n) || n === 'constructor' || n === 'prototype' || n.startsWith('__')) continue;
                seen.add(n);
                const d = Object.getOwnPropertyDescriptor(p, n);
                if (d.get || d.set) lines.push(indent + (d.set ? '' : 'readonly ') + n + ': any;');
                else if (typeof d.value === 'function') lines.push(indent + n + '(' + params(d.value).join(', ') + '): any;');
                else lines.push(indent + n + ': ' + typeOf(d.value) + ';');
            }
        return lines.sort().join('\n');
    };
    native.typings = ui => {
        const out = ['// JS Panel API, written by JS Panel ' + utils.Version + ' from the running engine.', ''];
        for (const [name, kind] of classes) out.push('interface ' + name + ' {\n' + body(native.proto(kind), '    ') + '\n}', '');
        for (const name of Object.keys(globalThis).filter(n => ident.test(n) && !n.startsWith('__') && n !== 'Intl').sort()) {
            const v = globalThis[name];
            if (typeof v === 'function') out.push('declare function ' + name + '(' + params(v).join(', ') + '): any;');
            else if (v && typeof v === 'object') out.push('declare const ' + name + ': {\n' + body(v, '    ') + '\n};');
            else out.push('declare const ' + name + ': ' + typeOf(v) + ';');
        }
        if (ui) {
            out.push('', "declare module 'jsp:ui' {");
            for (const name of Object.keys(ui).sort()) {
                const v = ui[name];
                if (/^class\b/.test(Function.prototype.toString.call(v)))
                    out.push('    export class ' + name + ' {\n        constructor(options?: any);\n' + body(v.prototype, '        ') + '\n    }');
                else out.push('    export function ' + name + '(' + params(v).join(', ') + '): any;');
            }
            out.push('}');
        }
        return out.join('\n') + '\n';
    };
    const watch = (label, o) => {
        const base = Object.getPrototypeOf(o);
        let names = null;
        const alias = key => {
            const find = () => names.get(key.toLowerCase());
            if (!names || find() === undefined) names = new Map(Object.getOwnPropertyNames(o).map(n => [n.toLowerCase(), n]));
            const real = find();
            return real !== key ? real : undefined;
        };
        Object.setPrototypeOf(o, new Proxy(base, {
            get(target, key, receiver) {
                if (typeof key !== 'string' || key in target) return Reflect.get(target, key, receiver);
                if (native.caseless) {
                    const real = alias(key);
                    if (real !== undefined) return receiver[real];
                }
                if (/^[A-Z]/.test(key)) native.missing(label, key);
                return undefined;
            },
            set(target, key, value, receiver) {
                if (native.caseless && typeof key === 'string' && !(key in target)) {
                    const real = alias(key);
                    if (real !== undefined) {
                        receiver[real] = value;
                        return true;
                    }
                }
                if (typeof key === 'string' && /^[A-Z]/.test(key) && !(key in target)) native.defined(label, key);
                return Reflect.set(target, key, value, receiver);
            },
        }));
    };
    for (const [label, o] of [['fb', fb], ['gdi', gdi], ['utils', utils], ['window', window], ['plman', plman], ['panelsui', panelsui]]) watch(label, o);
    for (const [label, kind] of classes) watch(label, native.proto(kind));
})();
)JS";

const char* const kLodashMixins = R"JS(
if (!_.sortByOrder) _.sortByOrder = _.orderBy;
_.mixin({
    nest(collection, keys) {
        const list = Array.isArray(keys) ? keys : [keys];
        if (!list.length) return collection;
        const [first, ...rest] = list;
        return _.mapValues(_.groupBy(collection, first), group => _.nest(group, rest));
    },
});
)JS";

const char* const kJsp3Prelude = R"JS(
(function () {
    const native = __jsp;
    native.caseless = true;
    const gp = native.proto('gr'), hp = native.proto('handle'), lp = native.proto('list');
    const smp = { FillEllipse: gp.FillEllipse, DrawEllipse: gp.DrawEllipse, DrawImage: gp.DrawImage };
    const fonts = new Map();
    const fontObject = str => {
        const key = String(str || '');
        let f = fonts.get(key);
        if (f) return f;
        let o = {};
        try { o = key ? JSON.parse(key) : {}; } catch (e) { o = {}; }
        if (Array.isArray(o)) o = o[0] || {};
        const style = ((o.Weight || 400) >= 600 ? 1 : 0) | (o.Style ? 2 : 0) | (o.Underline ? 4 : 0);
        f = gdi.Font(o.Name || 'Segoe UI', o.Size || 16, style);
        fonts.set(key, f);
        return f;
    };
    const fontString = f => JSON.stringify({ Name: f.Name, Size: f.Size, Weight: f.Style & 1 ? 700 : 400, Style: f.Style & 2 ? 2 : 0, Stretch: 5 });
    const codes = /\$rgb\((\d+)\s*,\s*(\d+)\s*,\s*(\d+)\)|\$rgb\(\)|\x03([0-9A-Fa-f]{6})?(?:\|[0-9A-Fa-f]{6})?\x03|\$font\(([^)]*)\)/g;
    const plain = t => String(t === undefined || t === null ? '' : t).replace(codes, '');
    const runsOf = (text, font, colour) => {
        const runs = [];
        let c = colour, f = font, last = 0, m;
        const push = end => { if (end > last) runs.push({ text: text.slice(last, end), colour: c, font: f }); };
        codes.lastIndex = 0;
        while ((m = codes.exec(text))) {
            push(m.index);
            last = codes.lastIndex;
            if (m[1] !== undefined) c = (0xff000000 | (m[1] << 16) | (m[2] << 8) | +m[3]) >>> 0;
            else if (m[4] !== undefined) { const v = parseInt(m[4], 16); c = (0xff000000 | ((v & 0xff) << 16) | (v & 0xff00) | (v >>> 16)) >>> 0; }
            else if (m[5] !== undefined) {
                const a = m[5].split(',').map(s => s.trim());
                f = a[0] ? JSON.stringify({ Name: a[0], Size: +a[1] || 16, Weight: +a[2] || 400, Style: +a[3] || 0, Underline: a[4] === '1' }) : font;
            } else if (m[0].startsWith('$font')) f = font;
            else c = colour;
        }
        push(text.length);
        return runs;
    };
    const rangeRuns = (text, font, ranges) => {
        const runs = [];
        let at = 0;
        for (const r of ranges.slice().sort((a, b) => a.Start - b.Start)) {
            if (r.Start > at) runs.push({ text: text.slice(at, r.Start), colour: 0xff000000, font });
            runs.push({ text: text.slice(r.Start, r.Start + r.Length), colour: r.Colour, font });
            at = r.Start + r.Length;
        }
        if (at < text.length) runs.push({ text: text.slice(at), colour: 0xff000000, font });
        return runs;
    };
    const brushOf = c => {
        if (typeof c !== 'string') return null;
        try {
            const b = JSON.parse(c);
            return b && !Array.isArray(b) && Array.isArray(b.Stops) && b.Stops.length ? b : null;
        } catch (e) { return null; }
    };
    const mix = (a, b, t) => {
        const ch = s => Math.round(((a >>> s) & 0xff) * (1 - t) + ((b >>> s) & 0xff) * t);
        return ((ch(24) << 24) | (ch(16) << 16) | (ch(8) << 8) | ch(0)) >>> 0;
    };
    const solid = c => {
        if (typeof c === 'number') return c;
        const b = brushOf(c);
        if (b) return b.Stops.length > 1 ? mix(b.Stops[0][1], b.Stops[b.Stops.length - 1][1], 0.5) : b.Stops[0][1];
        try {
            const a = JSON.parse(c);
            const first = Array.isArray(a) ? a[0] : a;
            if (first && typeof first.Colour === 'number') return first.Colour;
        } catch (e) {}
        return 0xff000000;
    };
    const fillBrush = (gr, x, y, w, h, b) => {
        if (!b.Start || !b.End) { gr.FillSolidRect(x, y, w, h, solid(JSON.stringify(b))); return; }
        const dx = b.End[0] - b.Start[0], dy = b.End[1] - b.Start[1];
        const vertical = Math.abs(dy) >= Math.abs(dx);
        const stops = b.Stops.slice().sort((p, q) => p[0] - q[0]);
        const len = vertical ? h : w, flip = vertical ? dy < 0 : dx < 0;
        if (stops[0][0] > 0) stops.unshift([0, stops[0][1]]);
        if (stops[stops.length - 1][0] < 1) stops.push([1, stops[stops.length - 1][1]]);
        for (let i = 0; i + 1 < stops.length; ++i) {
            const a = Math.round(stops[i][0] * len), z = Math.round(stops[i + 1][0] * len);
            if (z <= a) continue;
            const from = flip ? len - z : a, c1 = flip ? stops[i + 1][1] : stops[i][1], c2 = flip ? stops[i][1] : stops[i + 1][1];
            if (vertical) gr.FillGradRect(x, y + from, w, z - a, 90, c1, c2);
            else gr.FillGradRect(x + from, y, z - a, h, 0, c1, c2);
        }
    };
    const format = (ta, pa, ww, trim) => {
        const align = [0, 2, 1, 0][ta | 0] || 0, line = [0, 2, 1][pa | 0] || 0, cut = [0, 3, 4][trim | 0] || 0;
        return ((align << 28) | (line << 24) | (cut << 20) | ((ww | 0) === 1 ? 0x1000 : 0)) >>> 0;
    };
    const write = function (text, font, colour, x, y, w, h, ta, pa, ww, trim) {
        const raw = String(text === undefined || text === null ? '' : text);
        let ranges = null;
        if (typeof colour === 'string') try { const a = JSON.parse(colour); if (Array.isArray(a)) ranges = a; } catch (e) {}
        codes.lastIndex = 0;
        const styled = codes.test(raw) || ranges;
        if (!styled || raw.includes('\n')) {
            this.DrawString(plain(raw), fontObject(font), solid(colour), x, y, w, h, format(ta, pa, ww, trim));
            return;
        }
        const runs = ranges ? rangeRuns(raw, font, ranges) : runsOf(raw, font, solid(colour));
        const widths = runs.map(r => this.CalcTextWidth(r.text, fontObject(r.font)));
        const total = widths.reduce((a, b) => a + b, 0);
        let cx = x + ((ta | 0) === 1 ? w - total : (ta | 0) === 2 ? (w - total) / 2 : 0);
        runs.forEach((r, i) => {
            const right = Math.min(x + w, cx + widths[i]);
            if (right > cx && cx < x + w) {
                const lastFit = i === runs.length - 1 || cx + widths[i] >= x + w;
                this.DrawString(r.text, fontObject(r.font), r.colour, Math.round(cx), y, Math.round((lastFit ? x + w : right) - cx), h,
                                format(0, pa, 1, lastFit ? trim : 0));
            }
            cx += widths[i];
        });
    };
    Object.assign(gp, {
        Clear(c) { this.FillSolidRect(0, 0, 32767, 32767, solid(c)); },
        FillRectangle(x, y, w, h, c) {
            const b = brushOf(c);
            if (b) fillBrush(this, x, y, w, h, b);
            else this.FillSolidRect(x, y, w, h, solid(c));
        },
        DrawRectangle(x, y, w, h, lw, c) { this.DrawRect(x, y, w, h, lw, solid(c)); },
        FillRoundedRectangle(x, y, w, h, rx, ry, c) { this.FillRoundRect(x, y, w, h, rx, ry, solid(c)); },
        DrawRoundedRectangle(x, y, w, h, rx, ry, lw, c) { this.DrawRoundRect(x, y, w, h, rx, ry, lw, solid(c)); },
        FillEllipse(cx, cy, rx, ry, c) { smp.FillEllipse.call(this, cx - rx, cy - ry, rx * 2, ry * 2, solid(c)); },
        DrawEllipse(cx, cy, rx, ry, lw, c) { smp.DrawEllipse.call(this, cx - rx, cy - ry, rx * 2, ry * 2, lw, solid(c)); },
        DrawImage(img, dx, dy, dw, dh, sx, sy, sw, sh, opacity, angle) {
            smp.DrawImage.call(this, img, dx, dy, dw, dh, sx, sy, sw, sh, angle || 0, Math.round((opacity === undefined ? 1 : opacity) * 255));
        },
        WriteText: write, WriteText2: write, WriteTextSimple: write,
        WriteTextLayout(layout, colour, x, y, w, h, offset) {
            write.call(this, layout.text, layout.font, colour, x, y - (offset || 0), w, h + (offset || 0), layout.ta, layout.pa, layout.ww, layout.trim);
        },
        PushLayer(x, y, w, h) { native.pushClip(this, x, y, w, h); },
        PopLayer() { native.popClip(this); },
    });
    gp.DrawBitmap = gp.DrawImage;
    let measure = null;
    const measurer = () => measure || (measure = gdi.CreateImage(1, 1).GetGraphics());
    const fontOf = (name, size, weight, style) => JSON.stringify({ Name: name, Size: size, Weight: weight || 400, Style: style || 0 });
    utils.CalcTextWidth = (text, name, size, weight, style) => measurer().CalcTextWidth(plain(text), fontObject(fontOf(name, size, weight, style)));
    utils.CalcTextWidth2 = (text, font) => measurer().CalcTextWidth(plain(text), fontObject(font));
    const layout = (text, font, ta, pa, ww, trim) => ({
        text: String(text), font, ta, pa, ww, trim,
        CalcTextHeight(maxWidth) {
            return measurer().MeasureString(plain(this.text), fontObject(this.font), 0, 0, maxWidth, 100000, format(this.ta, this.pa, this.ww, 0)).Height;
        },
        Dispose() {},
    });
    utils.CreateTextLayout = (text, name, size, weight, style, stretch, ta, pa, ww, trim) => layout(text, fontOf(name, size, weight, style), ta, pa, ww, trim);
    utils.CreateTextLayout2 = (text, fonts, ta, pa, ww, trim) => layout(text, fonts, ta, pa, ww, trim);
    const smpFontDUI = window.GetFontDUI, smpFontCUI = window.GetFontCUI;
    window.GetFontDUI = t => fontString(smpFontDUI.call(window, t));
    window.GetFontCUI = t => fontString(smpFontCUI.call(window, t));
    Object.defineProperty(window, 'IsDefaultUI', { get: () => true });
    window.SetTooltipFont = () => {};
    let holder = null;
    const selection = () => holder || (holder = fb.AcquireUiSelectionHolder());
    window.SetSelection = list => selection().SetSelection(list);
    window.SetPlaylistSelectionTracking = () => selection().SetPlaylistSelectionTracking();
    window.SetPlaylistTracking = () => selection().SetPlaylistTracking();
    Object.defineProperty(fb, 'ComponentPath', { get: () => native.jsp3Path() });
    Object.defineProperty(fb, 'VersionString', { get: () => 'foobar2000 v' + fb.Version });
    Object.defineProperty(fb, 'CustomVolume', { get: () => -1 });
    fb.CheckComponent = name => utils.CheckComponent(name, true);
    fb.IsLibraryInitialised = () => true;
    fb.ShowPictureViewer = path => utils.Run(path);
    const smpInputBox = utils.InputBox, smpPicker = utils.ColourPicker;
    utils.InputBox = (prompt, title, def, errorOnCancel) => smpInputBox(window.ID, prompt, title, def === undefined ? '' : def, !!errorOnCancel);
    utils.TextBox = (prompt, title, def) => smpInputBox(window.ID, prompt, title, def === undefined ? '' : def, true);
    utils.ColourPicker = (def, errorOnCancel) => {
        const c = smpPicker(window.ID, def);
        if (errorOnCancel && c === def) throw new Error('Dialog window was closed');
        return c;
    };
    utils.MessageBox = (prompt, title, flags) => native.messageBox(String(prompt), String(title), flags | 0);
    utils.Run = (app, params) => native.shellRun(String(app) + (params ? ' ' + params : ''));
    utils.RunCmdAsync = (id, app, params) => utils.Run(app, params);
    utils.ReadUTF8 = path => utils.ReadTextFile(path, 65001);
    utils.IsFolder = path => utils.IsDirectory(path);
    utils.RemovePath = path => !!native.remove(String(path), false);
    utils.CopyFile = (from, to, overwrite) => !!native.copy(String(from), String(to), overwrite !== false);
    const vb = a => ({ toArray: () => a.slice() });
    const walk = (folder, files, recursive) => {
        const out = [];
        const visit = dir => {
            for (const e of native.list(String(dir)) || []) {
                if (e.dir) {
                    if (!files) out.push(e.path);
                    if (recursive) visit(e.path);
                } else if (files) out.push(e.path);
            }
        };
        visit(folder);
        return vb(out);
    };
    utils.ListFiles = (folder, recursive) => walk(folder, true, recursive);
    utils.ListFolders = (folder, recursive) => walk(folder, false, recursive);
    utils.GetLastModified = path => { const s = native.stat(String(path)); return s ? Math.floor(s.mtime / 1000) : 0; };
    utils.Now = () => Math.round(Date.now() / 1000);
    const pad = n => String(n).padStart(2, '0');
    utils.TimestampToDateString = ts => {
        const d = new Date(ts * 1000);
        return d.getFullYear() + '-' + pad(d.getMonth() + 1) + '-' + pad(d.getDate()) + ' ' + pad(d.getHours()) + ':' + pad(d.getMinutes()) + ':' + pad(d.getSeconds());
    };
    utils.DateStringToTimestamp = str => {
        const m = /^(\d{4})-(\d\d)-(\d\d) (\d\d):(\d\d):(\d\d)$/.exec(String(str));
        return m ? Math.round(new Date(+m[1], m[2] - 1, +m[3], +m[4], +m[5], +m[6]).getTime() / 1000) : 0;
    };
    utils.ReplaceIllegalChars = (str, modern, strip) => {
        const map = { '"': "''", '\\': '⧵', '/': '⁄', '*': '∗', '|': '∣', ':': '∶', '<': '˂', '>': '˃', '?': '？' };
        let s = String(str).replace(/["\\/*|:<>?]/g, c => modern === false ? (c === '"' ? "''" : '_') : map[c]);
        if (strip) s = s.replace(/[. ]+$/, '');
        return s;
    };
    utils.ConvertToAscii = str => String(str).normalize('NFD').replace(/[̀-ͯ]/g, '').replace(/[^\x00-\x7f]/g, '?');
    plman.GetPlaylistItemCount = p => plman.PlaylistItemCount(p);
    plman.GetPlaylistSelectedIndexes = p => {
        const out = [];
        for (let i = 0, n = plman.PlaylistItemCount(p); i < n; ++i) if (plman.IsPlaylistItemSelected(p, i)) out.push(i);
        return vb(out);
    };
    plman.InvertSelection = p => {
        const sel = [], unsel = [];
        for (let i = 0, n = plman.PlaylistItemCount(p); i < n; ++i) (plman.IsPlaylistItemSelected(p, i) ? sel : unsel).push(i);
        plman.SetPlaylistSelection(p, sel, false);
        plman.SetPlaylistSelection(p, unsel, true);
    };
    plman.RemovePlaylists = indexes => {
        const list = (indexes && indexes.toArray ? indexes.toArray() : Array.from(indexes || [])).sort((a, b) => b - a);
        for (const i of list) plman.RemovePlaylist(i);
        return list.length > 0;
    };
    plman.GetPlaybackOrders = () => vb(['Default', 'Repeat (playlist)', 'Repeat (track)', 'Random', 'Shuffle (tracks)', 'Shuffle (albums)', 'Shuffle (folders)']);
    const actions = ['AddItems', 'RemoveItems', 'ReorderItems', 'ReplaceItems', 'RenamePlaylist', 'RemovePlaylist', 'ExecuteDefaultAction'];
    plman.GetPlaylistLockFilterMask = p => plman.GetPlaylistLockedActions(p).reduce((m, a) => m | (1 << actions.indexOf(a)), 0);
    plman.AddPlaylistLock = (p, mask) => { plman.SetPlaylistLockedActions(p, actions.filter((a, i) => mask & (1 << i))); return true; };
    plman.RemovePlaylistLock = p => { plman.SetPlaylistLockedActions(p, []); return true; };
    plman.InsertPlaylistItemsFilter = (p, base, list, select) => plman.InsertPlaylistItems(p, base, list, select);
    plman.MovePlaylistSelectionV2 = (p, pos) => {
        const sel = plman.GetPlaylistSelectedIndexes(p).toArray();
        if (sel.length) plman.MovePlaylistSelection(p, pos - sel[0]);
    };
    Object.assign(lp, {
        AddItem(h) { this.Add(h); }, AddItems(l) { this.AddRange(l); }, GetItem(i) { return this.Item(i); },
        InsertItem(i, h) { this.Insert(i, h); }, InsertItems(i, l) { this.InsertRange(i, l); },
        RemoveByIdx(i) { this.RemoveById(i); }, RemoveFromIdx(i, n) { this.RemoveRange(i, n); },
        SortByPath() { this.OrderByPath(); }, SortByRelativePath() { this.OrderByRelativePath(); },
        SortByFormat(tf, direction) { this.OrderByFormat(fb.TitleFormat(String(tf)), direction); },
        CopyToClipboard() { return fb.CopyHandleListToClipboard(this); },
        Dispose() {},
        GetOtherInfo() {
            const general = {}, location = {};
            if (this.Count) {
                const h = this.Item(0), info = h.GetFileInfo();
                for (let i = 0; i < info.InfoCount; ++i) general[info.InfoName(i)] = info.InfoValue(i);
                const path = h.Path, cut = Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
                location['File name' + (this.Count > 1 ? 's' : '')] = path.slice(cut + 1);
                location['Folder name'] = path.slice(0, cut);
                location['Total size'] = utils.FormatFileSize(this.CalcTotalSize());
                general['Duration'] = utils.FormatDuration(this.CalcTotalDuration());
            }
            return JSON.stringify({ General: general, Location: location });
        },
        Reverse() {
            const items = [];
            for (let i = 0; i < this.Count; ++i) items.push(this.Item(i));
            this.RemoveAll();
            for (let i = items.length - 1; i >= 0; --i) this.Add(items[i]);
        },
        Randomise() {
            const items = [];
            for (let i = 0; i < this.Count; ++i) items.push(this.Item(i));
            for (let i = items.length - 1; i > 0; --i) { const j = Math.floor(Math.random() * (i + 1)); [items[i], items[j]] = [items[j], items[i]]; }
            this.RemoveAll();
            for (const h of items) this.Add(h);
        },
    });
    Object.assign(native.proto('info'), { Dispose() {} });
    Object.defineProperty(Array.prototype, 'toArray', { value() { return this; }, configurable: true, writable: true });
    const ip = native.proto('image');
    Object.defineProperty(ip, 'Path', { get() { return native.imagePath(this); }, configurable: true });
    Object.assign(ip, {
        CreateBitmap() { return this; },
        FlipRotate(mode) { this.RotateFlip(mode); },
        ApplyEffect() {},
    });
    gp.DrawImageWithMask = function (img, mask, x, y, w, h) {
        const c = img.Resize(w, h), m = mask.Resize(w, h);
        c.ApplyMask(m);
        this.DrawImage(c, x, y, w, h, 0, 0, w, h);
    };
    utils.LoadImage = (path, maxSize) => {
        let img = null;
        try { img = gdi.Image(path); } catch (e) { return null; }
        if (img && maxSize > 0 && (img.Width > maxSize || img.Height > maxSize)) {
            const s = maxSize / Math.max(img.Width, img.Height);
            const from = img.Path;
            img = img.Resize(Math.max(1, Math.round(img.Width * s)), Math.max(1, Math.round(img.Height * s)));
            native.imagePath(img, from);
        }
        return img;
    };
    utils.LoadImageAsync = (id, path) => {
        gdi.LoadImageAsyncV2(id, path).then(img => { if (typeof on_load_image_done === 'function') on_load_image_done(path, img); });
    };
    utils.LoadBitmap = utils.LoadImage;
    utils.CreateImage = (w, h) => gdi.CreateImage(w, h);
    utils.ShowPopupMessage = (text, title) => fb.ShowPopupMessage(text, title);
    utils.HashString = str => {
        let h = 0xcbf29ce484222325n;
        for (const c of unescape(encodeURIComponent(String(str)))) h = BigInt.asUintN(64, (h ^ BigInt(c.charCodeAt(0))) * 0x100000001b3n);
        return h.toString(16).padStart(16, '0');
    };
    utils.RemoveFolderRecursive = path => !!native.remove(String(path), true);
    utils.DownloadFileAsync = (id, url, path) => {
        native.download(String(url), String(path)).then(ok => {
            if (typeof on_download_file_done === 'function') on_download_file_done(path, !!ok, ok ? '' : 'download failed');
        });
    };
    utils.DownloadImageAsync = (id, url) => {
        const file = fb.ProfilePath + 'foo_js_panel' + (native.os === 'windows' ? '\\' : '/') + 'cache' + (native.os === 'windows' ? '\\' : '/') + utils.HashString(url);
        native.download(String(url), file).then(ok => {
            if (typeof on_download_image_done !== 'function') return;
            const img = ok ? utils.LoadImage(file) : null;
            native.remove(file, false);
            on_download_image_done(url, img);
        });
    };
    fb.GetAlbumArtStub = artId => native.artStub(artId || 0);
    fb.GetAudioChunk = (duration, offset) => native.audioChunk(duration, offset || 0);
    fb.AddLocationsAsync = () => 0;
    plman.SortPlaylistsByName = direction => {
        const desc = direction === -1;
        for (let i = 0; i < plman.PlaylistCount; ++i) {
            let best = i;
            for (let j = i + 1; j < plman.PlaylistCount; ++j) {
                const c = plman.GetPlaylistName(j).localeCompare(plman.GetPlaylistName(best), undefined, { numeric: true, sensitivity: 'base' });
                if (desc ? c > 0 : c < 0) best = j;
            }
            if (best !== i) plman.MovePlaylist(best, i);
        }
    };
    plman.SelectQueryItems = (p, query) => {
        const items = plman.GetPlaylistItems(p), match = fb.GetQueryItems(items, query), want = [];
        for (let i = 0; i < items.Count; ++i) if (match.Find(items.Item(i)) >= 0) want.push(i);
        plman.ClearPlaylistSelection(p);
        plman.SetPlaylistSelection(p, want, true);
    };
    plman.ShowPlaylistLockUI = () => {};
    Object.defineProperty(plman, 'RecyclerCount', { get: () => native.recycler('count') });
    plman.GetRecyclerName = i => native.recycler('name', i);
    plman.GetRecyclerItems = i => native.recycler('items', i);
    plman.RecyclerPurge = indexes => native.recycler('purge', Array.isArray(indexes) ? indexes : indexes && indexes.toArray ? indexes.toArray() : [indexes]);
    plman.RecyclerRestore = i => native.recycler('restore', i);
    const tfp = Object.getPrototypeOf(fb.TitleFormat(''));
    tfp.EvalPlaylistItem = function (p, i) { return this.EvalWithMetadb(plman.GetPlaylistItems(p).Item(i)); };
    tfp.EvalActivePlaylistItem = function (i) { return this.EvalPlaylistItem(plman.ActivePlaylist, i); };
    Object.getPrototypeOf(window.CreatePopupMenu()).SetDefault = function () {};
    Object.assign(hp, {
        Dispose() {},
        GetAlbumArtThumbAsync(id, artId) { utils.GetAlbumArtAsync(id, this, artId || 0); },
        GetAlbumArtEmbedded(artId) { return utils.GetAlbumArtV2(this, artId || 0); },
        ShowAlbumArtViewer() {}, ShowAlbumArtViewer2() {},
        IsInLibrary() { return fb.IsMetadbInMediaLibrary(this); },
        GetAlbumArtAsync(id, artId) { utils.GetAlbumArtAsync(id, this, artId || 0); },
        GetAlbumArt(artId) { return utils.GetAlbumArtV2(this, artId || 0); },
    });
})();
)JS";

const char* const kWshPrelude = R"JS(
(function (features) {
    const native = __jsp;
    const v14 = features.includes('v1.4');
    native.caseless = true;
    Object.defineProperty(Array.prototype, 'toArray', { value() { return this; }, configurable: true, writable: true });
    function VBArray(a) {
        if (!(this instanceof VBArray)) return new VBArray(a);
        this.items = a instanceof VBArray ? a.items.slice() : Array.from(a || []);
    }
    Object.assign(VBArray.prototype, {
        toArray() { return this.items.slice(); }, getItem(i) { return this.items[i]; },
        lbound() { return 0; }, ubound() { return this.items.length - 1; }, dimensions() { return 1; },
    });
    function Enumerator(c) {
        if (!(this instanceof Enumerator)) return new Enumerator(c);
        this.items = c === undefined || c === null ? []
                   : typeof c[Symbol.iterator] === 'function' ? Array.from(c)
                   : typeof c.Item === 'function' ? Array.from({ length: c.Count | 0 }, (_, i) => c.Item(i)) : [];
        this.at = 0;
    }
    Object.assign(Enumerator.prototype, {
        atEnd() { return this.at >= this.items.length; }, item() { return this.items[this.at]; },
        moveNext() { ++this.at; }, moveFirst() { this.at = 0; },
    });
    Object.assign(globalThis, {
        VBArray, Enumerator, CollectGarbage() {},
        ScriptEngine: () => 'JScript', ScriptEngineMajorVersion: () => 5, ScriptEngineMinorVersion: () => 8, ScriptEngineBuildVersion: () => 0,
    });
    globalThis.on_colours_changed = function () { if (typeof on_colors_changed === 'function') on_colors_changed(); };
    window.GetColorCUI = window.GetColourCUI;
    window.GetColorDUI = window.GetColourDUI;
    window.GetBackgroundImage = () => null;
    utils.GetSysColor = utils.GetSysColour;
    utils.GetAlbumArt = () => null;
    utils.GetAlbumArtEmbedded = () => null;
    utils.PathWildcardMatch = (pattern, str) =>
        new RegExp('^' + String(pattern).replace(/[.+^${}()|[\]\\]/g, '\\$&').replace(/\*/g, '.*').replace(/\?/g, '.') + '$', 'i').test(String(str));
    for (const name of ['PlaylistCount', 'ActivePlaylist', 'PlayingPlaylist', 'PlaybackOrder'])
        Object.defineProperty(fb, name, { get: () => plman[name], set: v => { plman[name] = v; }, configurable: true });
    for (const name of ['PlaylistItemCount', 'GetPlaylistName', 'CreatePlaylist', 'RemovePlaylist', 'MovePlaylist', 'RenamePlaylist',
                        'DuplicatePlaylist', 'IsAutoPlaylist', 'CreateAutoPlaylist', 'ShowAutoPlaylistUI'])
        fb[name] = (...a) => plman[name](...a);
    plman.GetPlaybackQueueCount = () => plman.GetPlaybackQueueHandles().Count;
    plman.IsPlaybackQueueActive = () => plman.GetPlaybackQueueCount() > 0;
    plman.GetPlaylistFocusItemHandle = force => fb.GetFocusItem(force);
    plman.InsertPlaylistItemsFilter = (p, base, handles, select) => {
        const present = plman.GetPlaylistItems(p), fresh = fb.CreateHandleList();
        for (let i = 0; i < handles.Count; ++i) {
            const h = handles.Item(i);
            if (present.Find(h) < 0 && fresh.Find(h) < 0) fresh.Add(h);
        }
        return plman.InsertPlaylistItems(p, base, fresh, select);
    };
    const timers = new Map();
    const timer = (repeat, delay) => {
        const t = { ID: 0, Dispose() { window.KillTimer(t); } };
        const fire = () => {
            if (!repeat) timers.delete(t.ID);
            if (typeof on_timer === 'function') on_timer(t.ID);
        };
        t.ID = repeat ? window.SetInterval(fire, delay) : window.SetTimeout(fire, delay);
        timers.set(t.ID, t);
        return t;
    };
    window.CreateTimerInterval = delay => timer(true, delay);
    window.CreateTimerTimeout = delay => timer(false, delay);
    window.KillTimer = t => { if (t && timers.delete(t.ID)) window.ClearInterval(t.ID); };
    let watched = null;
    window.WatchMetadb = h => { if (!v14) watched = h || null; };
    window.UnWatchMetadb = () => { watched = null; };
    window.CreateTooltip().Dispose = () => {};
    native.proto('font').Dispose = function () {};
    native.proto('list').Dispose = function () {};
    native.proto('tf').Dispose = function () {};
    const gp = native.proto('gr'), measureString = gp.MeasureString;
    gp.MeasureString = function (...a) {
        const r = measureString.apply(this, a);
        Object.assign(r, { x: r.X, y: r.Y, lines: r.Lines, chars: r.Chars });
        return r;
    };
    const ip = native.proto('image');
    ip.GetColorScheme = function (max) { return this.GetColourScheme(max); };
    ip.BoxBlur = function (radius, iteration) { for (let i = 0; i < (iteration || 1); ++i) this.StackBlur(radius); };
    gdi.CreateStyleTextRender = () => {
        let colour = 0xff000000, edge = 0, edgeWidth = 0, glow = false, shadow = null, shadowOn = false;
        const ring = [[-1, 0], [1, 0], [0, -1], [0, 1], [-1, -1], [1, 1], [-1, 1], [1, -1]];
        const halo = (g, str, font, x, y, w, h, flags) => {
            const p = edgeWidth, img = gdi.CreateImage(w + 2 * p, h + 2 * p), ig = img.GetGraphics();
            ig.DrawString(str, font, (edge | 0xff000000) >>> 0, p, p, w, h, flags);
            img.ReleaseGraphics(ig);
            img.StackBlur(p);
            const alpha = Math.round(255 * (1 - Math.pow(1 - ((edge >>> 24) & 0xff) / 255, p)));
            g.DrawImage(img, x - p, y - p, w + 2 * p, h + 2 * p, 0, 0, w + 2 * p, h + 2 * p, 0, alpha);
        };
        const draw = (g, str, font, x, y, w, h, flags) => {
            if (shadowOn && shadow) g.DrawString(str, font, shadow.colour, x + shadow.dx, y + shadow.dy, w, h, flags);
            if (edgeWidth > 0 && glow) halo(g, str, font, x, y, w, h, flags);
            else if (edgeWidth > 0)
                for (const [dx, dy] of ring) g.DrawString(str, font, edge, x + dx * edgeWidth, y + dy * edgeWidth, w, h, flags);
            g.DrawString(str, font, colour, x, y, w, h, flags);
            return true;
        };
        const style = (isGlow, text, around, width) => {
            glow = isGlow;
            colour = text;
            edge = around;
            edgeWidth = Math.max(0, Math.round(width || 0));
        };
        return {
            OutLineText(text, around, width) { style(false, text, around, width); },
            GlowText(text, around, width) { style(true, text, around, width); },
            DoubleOutLineText(text, around, around2, width) { style(false, text, around, width); },
            EnableShadow(on) { shadowOn = !!on; },
            ResetShadow() { shadowOn = false; shadow = null; },
            Shadow(c, thickness, dx, dy) { shadow = { colour: c, dx: dx || 0, dy: dy || 0 }; },
            DiffusedShadow(c, thickness, dx, dy) { shadow = { colour: c, dx: dx || 0, dy: dy || 0 }; },
            SetShadowBackgroundColor() {}, SetShadowBackgroundImage() {}, SetPngImage() {}, Dispose() {},
            RenderStringPoint(g, str, font, x, y, flags) {
                return draw(g, str, font, x, y, g.CalcTextWidth(str, font) + 1, g.CalcTextHeight(str, font), flags || 0);
            },
            RenderStringRect(g, str, font, x, y, w, h, flags) { return draw(g, str, font, x, y, w, h, flags || 0); },
        };
    };
    native.wshReady = watching => {
        if (v14) return;
        if (typeof on_selection_changed === 'function') {
            const original = on_selection_changed;
            globalThis.on_selection_changed = () => original(fb.GetSelection());
        }
        if (watching && typeof on_metadb_changed === 'function') {
            const original = on_metadb_changed;
            globalThis.on_metadb_changed = (list, fromhook) => {
                if (!watched) return;
                for (let i = 0; i < list.Count; ++i)
                    if (list.Item(i).Compare(watched)) return original(watched, fromhook);
            };
        }
    };
})
)JS";

}

std::string component_doc_name(const std::string& component, const std::string& path) {
    if (component.empty()) return {};
    const auto fold = [](std::string s) {
        s = std::filesystem::path(fix_path(std::move(s))).lexically_normal().generic_string();
        std::replace(s.begin(), s.end(), '\\', '/');
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    };
    std::string dir = fold(component);
    if (dir.back() != '/') dir += '/';
    const std::string file = fold(path);
    if (file.compare(0, dir.size(), dir) != 0) return {};
    const std::string rest = file.substr(dir.size());
    for (const char* name : { "Flags.js", "Helpers.js", "Codepages.js" }) {
        std::string doc = std::string("docs/") + name;
        std::string lower = doc;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (rest == lower) return doc;
    }
    return {};
}

namespace {

JSValue global_include(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    JsEngine::Impl* e = I(ctx);
    const std::string spec = fix_path(arg_str(ctx, argc, argv, 0));
    std::vector<std::string> candidates;
    if (is_absolute(spec)) candidates.push_back(spec);
    else {
        const JSAtom caller = JS_GetScriptOrModuleName(ctx, 1);
        if (caller != JS_ATOM_NULL) {
            const char* name = JS_AtomToCString(ctx, caller);
            if (name && *name && *name != '<') candidates.push_back(script_dir_of(name) + spec);
            JS_FreeCString(ctx, name);
            JS_FreeAtom(ctx, caller);
        }
        candidates.push_back(script_relative(e, spec));
        if (const std::filesystem::path pkg = package_dir(e); !pkg.empty()) candidates.push_back((pkg / "scripts" / spec).generic_string());
        if (const std::string component = fix_path(e->host.component_path()); !component.empty()) candidates.push_back(component + spec);
    }
    std::string path, source;
    bool bundled = false;
    for (const std::string& c : candidates) {
        const std::string normal = std::filesystem::path(c).lexically_normal().generic_string();
        if (e->host.read_text_file(normal, source)) {
            path = normal;
            break;
        }
    }
    for (size_t i = 0; path.empty() && i < candidates.size(); ++i) {
        const std::string normal = std::filesystem::path(candidates[i]).lexically_normal().generic_string();
        if (const std::string name = component_doc_name(e->host.component_path(), normal); !name.empty() && !(source = e->host.bundled_import(name)).empty()) {
            path = normal;
            bundled = true;
        }
    }
    if (path.empty()) {
        const std::string shown = std::filesystem::path(candidates.front()).lexically_normal().make_preferred().string();
        return throw_api_error(ctx, "include failed:\nPath does not point to a valid file: %s", shown.c_str());
    }
    bool always = false;
    if (argc > 1 && JS_IsObject(argv[1])) {
        JSValue v = JS_GetPropertyStr(ctx, argv[1], "always_evaluate");
        always = JS_ToBool(ctx, v) > 0;
        JS_FreeValue(ctx, v);
    }
    if (!e->included.insert(path).second && !always) return JS_UNDEFINED;
    source = patch_theme_source(path, std::move(source));
    if (!bundled) e->files.push_back(path);
    e->includeDirs.push_back(script_dir_of(path));
    JSValue r = JS_Eval(ctx, source.data(), source.size(), path.c_str(), JS_EVAL_TYPE_GLOBAL);
    e->includeDirs.pop_back();
    if (JS_IsException(r)) return r;
    JS_FreeValue(ctx, r);
    return JS_UNDEFINED;
}

bool is_module_source(const std::string& source) {
    size_t start = 0;
    while (start < source.size()) {
        size_t end = source.find('\n', start);
        if (end == std::string::npos) end = source.size();
        size_t i = source.find_first_not_of(" \t", start);
        if (i < end) {
            const std::string_view line(source.data() + i, end - i);
            for (std::string_view kw : { std::string_view("import"), std::string_view("export") }) {
                if (line.substr(0, kw.size()) != kw || line.size() == kw.size()) continue;
                const char next = line[kw.size()];
                if (next == ' ' || next == '{' || next == '*' || next == '\'' || next == '"' || next == '\t') return true;
            }
        }
        start = end + 1;
    }
    return false;
}

char* module_normalize(JSContext* ctx, const char* base, const char* name, void* opaque) {
    auto* e = static_cast<JsEngine::Impl*>(opaque);
    if (std::string_view(name).rfind("jsp:", 0) == 0) return js_strdup(ctx, name);
    std::string path = fix_path(name);
    if (!is_absolute(path)) {
        const std::string dir = script_dir_of(base ? fix_path(base) : std::string());
        path = (dir.empty() ? e->dir : dir) + path;
    }
    path = std::filesystem::path(path).lexically_normal().generic_string();
    return js_strdup(ctx, path.c_str());
}

JSModuleDef* module_load(JSContext* ctx, const char* name, void* opaque) {
    auto* e = static_cast<JsEngine::Impl*>(opaque);
    std::string source;
    if (std::string_view(name).rfind("jsp:", 0) == 0) {
        if (std::string_view(name) != "jsp:ui") {
            JS_ThrowReferenceError(ctx, "import: no built-in module %s", name);
            return nullptr;
        }
        source = ui_module_js();
    } else if (!e->host.read_text_file(name, source)) {
        JS_ThrowReferenceError(ctx, "import: can't read %s", name);
        return nullptr;
    } else e->files.push_back(name);
    JSValue fn = JS_Eval(ctx, source.data(), source.size(), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(fn)) return nullptr;
    auto* m = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(fn));
    JS_FreeValue(ctx, fn);
    return m;
}

int interrupt(JSContext*, void* opaque) {
    auto* e = static_cast<JsEngine::Impl*>(opaque);
    return e->deadline != 0 && now_ms() > e->deadline;
}

void add_object(JSContext* ctx, JSValueConst global, const char* name, const JSCFunctionListEntry* fns, int n) {
    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, obj, fns, n);
    JS_SetPropertyStr(ctx, global, name, obj);
}

void add_class(JSContext* ctx, JSClassID id, const JSCFunctionListEntry* fns, int n) {
    JSValue proto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, proto, fns, n);
    JS_SetClassProto(ctx, id, proto);
}

template <std::size_t N> constexpr int count(const JSCFunctionListEntry (&)[N]) { return (int)N; }

}

JsEngine::Impl::Impl(JsHost& hst, int budget) : host(hst), budgetMs(budget) {
    rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, kMemoryLimit);
    JS_SetMaxStackSize(rt, 1024 * 1024);
    JS_SetInterruptHandler(rt, interrupt, this);
    JS_SetModuleLoaderFunc(rt, module_normalize, module_load, this);
    JS_NewClassID(rt, &g_grClass);
    JS_NewClassID(rt, &g_fontClass);
    JS_NewClassID(rt, &g_tfClass);
    JS_NewClassID(rt, &g_handleClass);
    JS_NewClassID(rt, &g_listClass);
    JS_NewClassID(rt, &g_bitmapClass);
    JS_NewClassID(rt, &g_infoClass);
    JS_NewClassID(rt, &g_menuClass);
    JS_NewClassID(rt, &g_menuManagerClass);
    const JSClassDef grDef{ "GdiGraphics", graphics_finalizer, nullptr, nullptr, nullptr };
    const JSClassDef fontDef{ "GdiFont", font_finalizer, nullptr, nullptr, nullptr };
    const JSClassDef tfDef{ "FbTitleFormat", tf_finalizer, nullptr, nullptr, nullptr };
    JS_NewClass(rt, g_grClass, &grDef);
    JS_NewClass(rt, g_fontClass, &fontDef);
    JS_NewClass(rt, g_tfClass, &tfDef);
    const JSClassDef handleDef{ "FbMetadbHandle", handle_finalizer, nullptr, nullptr, nullptr };
    const JSClassDef listDef{ "FbMetadbHandleList", list_finalizer, nullptr, nullptr, &kListExotic };
    const JSClassDef bitmapDef{ "GdiBitmap", bitmap_finalizer, nullptr, nullptr, nullptr };
    JS_NewClass(rt, g_handleClass, &handleDef);
    JS_NewClass(rt, g_listClass, &listDef);
    JS_NewClass(rt, g_bitmapClass, &bitmapDef);
    const JSClassDef infoDef{ "FbFileInfo", info_finalizer, nullptr, nullptr, nullptr };
    JS_NewClass(rt, g_infoClass, &infoDef);
    const JSClassDef menuDef{ "MenuObject", menu_finalizer, nullptr, nullptr, nullptr };
    const JSClassDef managerDef{ "MenuManager", manager_finalizer, nullptr, nullptr, nullptr };
    JS_NewClass(rt, g_menuClass, &menuDef);
    JS_NewClass(rt, g_menuManagerClass, &managerDef);
    ctx = JS_NewContext(rt);
    JS_SetContextOpaque(ctx, this);
    install_api();
}

JsEngine::Impl::~Impl() {
    if (error.empty()) {
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue window = JS_GetPropertyStr(ctx, global, "window");
        if (JS_IsObject(window)) JS_SetPropertyStr(ctx, window, "IsUnload", JS_TRUE);
        JS_FreeValue(ctx, window);
        JS_FreeValue(ctx, global);
        call("on_script_unload", 0, nullptr);
    }
    *alive = false;
    flush_properties();
    JS_FreeValue(ctx, props);
    free_pending();
    free_timers();
    free_deferred();
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
}

void JsEngine::Impl::install_api() {
    add_class(ctx, g_grClass, kGrFuncs, count(kGrFuncs));
    add_class(ctx, g_fontClass, kFontFuncs, count(kFontFuncs));
    add_class(ctx, g_tfClass, kTfFuncs, count(kTfFuncs));
    add_class(ctx, g_handleClass, kHandleFuncs, count(kHandleFuncs));
    add_class(ctx, g_listClass, kListFuncs, count(kListFuncs));
    add_class(ctx, g_bitmapClass, kBitmapFuncs, count(kBitmapFuncs));
    add_class(ctx, g_infoClass, kInfoFuncs, count(kInfoFuncs));
    add_class(ctx, g_menuClass, kMenuFuncs, count(kMenuFuncs));
    add_class(ctx, g_menuManagerClass, kMenuManagerFuncs, count(kMenuManagerFuncs));
    JSValue global = JS_GetGlobalObject(ctx);
    add_object(ctx, global, "window", kWindowFuncs, count(kWindowFuncs));
    add_object(ctx, global, "fb", kFbFuncs, count(kFbFuncs));
    add_object(ctx, global, "gdi", kGdiFuncs, count(kGdiFuncs));
    add_object(ctx, global, "console", kConsoleFuncs, count(kConsoleFuncs));
    add_object(ctx, global, "navidrome", kNavidromeFuncs, count(kNavidromeFuncs));
    add_object(ctx, global, "utils", kUtilsFuncs, count(kUtilsFuncs));
    add_object(ctx, global, "plman", kPlmanFuncs, count(kPlmanFuncs));
    add_object(ctx, global, "panelsui", kPanelsUiFuncs, count(kPanelsUiFuncs));
    JSValue native = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, native, kNativeFuncs, count(kNativeFuncs));
    JS_DefinePropertyValueStr(ctx, global, "__jsp", native, JS_PROP_CONFIGURABLE);
    JS_SetPropertyStr(ctx, global, "include", JS_NewCFunction(ctx, global_include, "include", 1));
    JS_FreeValue(ctx, global);
    JS_FreeValue(ctx, JS_Eval(ctx, kPrelude, std::strlen(kPrelude), "<prelude>", JS_EVAL_TYPE_GLOBAL));
}

void JsEngine::Impl::drain_jobs() {
    JSContext* jobCtx = nullptr;
    while (error.empty()) {
        const int r = JS_ExecutePendingJob(rt, &jobCtx);
        if (r == 0) break;
        if (r < 0) {
            report_exception();
            break;
        }
    }
    flush_properties();
    run_deferred();
    report_missing();
}

void JsEngine::Impl::report_missing() {
    if (running != runningBase || unreported.empty()) return;
    JSValue global = JS_GetGlobalObject(ctx);
    for (const std::string& name : std::exchange(unreported, {})) {
        const size_t dot = name.find('.');
        JSValue owner = JS_GetPropertyStr(ctx, global, name.substr(0, dot).c_str());
        bool present = false;
        if (JS_IsObject(owner)) {
            JSAtom key = JS_NewAtom(ctx, name.c_str() + dot + 1);
            present = JS_HasProperty(ctx, owner, key) > 0;
            JS_FreeAtom(ctx, key);
        }
        JS_FreeValue(ctx, owner);
        if (present) std::erase(missing, name);
        else host.missing_api(name);
    }
    JS_FreeValue(ctx, global);
}

void JsEngine::Impl::run_deferred() {
    while (running == runningBase && !deferred.empty() && error.empty()) {
        Deferred d = std::move(deferred.front());
        deferred.erase(deferred.begin());
        call(d.name.c_str(), (int)d.args.size(), d.args.data());
        for (JSValue v : d.args) JS_FreeValue(ctx, v);
    }
}

void JsEngine::Impl::free_deferred() {
    for (Deferred& d : deferred)
        for (JSValue v : d.args) JS_FreeValue(ctx, v);
    deferred.clear();
}

JSValueConst JsEngine::Impl::properties() {
    if (JS_IsUndefined(props)) {
        props = from_json(ctx, host.load_properties());
        if (!JS_IsObject(props) || JS_IsArray(props)) {
            JS_FreeValue(ctx, props);
            props = JS_NewObject(ctx);
        }
    }
    return props;
}

void JsEngine::Impl::flush_properties() {
    if (!propsDirty || !JS_IsObject(props)) return;
    propsDirty = false;
    host.save_properties(to_json(ctx, props));
}

bool JsEngine::Impl::eval(const std::string& source, const std::string& filename) {
    JSValue r;
    {
        Budget b(*this);
        r = JS_Eval(ctx, source.data(), source.size(), filename.c_str(), JS_EVAL_TYPE_GLOBAL);
    }
    if (JS_IsException(r)) {
        report_exception();
        return false;
    }
    JS_FreeValue(ctx, r);
    drain_jobs();
    return error.empty();
}

bool JsEngine::Impl::eval_module(const std::string& source, const std::string& filename) {
    {
        Budget b(*this);
        JSValue fn = JS_Eval(ctx, source.data(), source.size(), filename.c_str(), JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(fn)) {
            report_exception();
            return false;
        }
        auto* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(fn));
        JSValue done = JS_EvalFunction(ctx, fn);
        if (JS_IsException(done)) {
            report_exception();
            return false;
        }
        JSContext* jobCtx = nullptr;
        int job = 1;
        while (JS_PromiseState(ctx, done) == JS_PROMISE_PENDING && (job = JS_ExecutePendingJob(rt, &jobCtx)) > 0) {
        }
        if (job < 0) {
            JS_FreeValue(ctx, done);
            report_exception();
            return false;
        }
        if (JS_PromiseState(ctx, done) == JS_PROMISE_REJECTED) {
            JS_Throw(ctx, JS_PromiseResult(ctx, done));
            JS_FreeValue(ctx, done);
            report_exception();
            return false;
        }
        JS_FreeValue(ctx, done);
        JSValue ns = JS_GetModuleNamespace(ctx, module), global = JS_GetGlobalObject(ctx);
        JSPropertyEnum* names = nullptr;
        uint32_t n = 0;
        if (JS_GetOwnPropertyNames(ctx, &names, &n, ns, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
            for (uint32_t i = 0; i < n; ++i) {
                const char* key = JS_AtomToCString(ctx, names[i].atom);
                if (key && std::strcmp(key, "default") != 0) JS_SetProperty(ctx, global, names[i].atom, JS_GetProperty(ctx, ns, names[i].atom));
                JS_FreeCString(ctx, key);
            }
            JS_FreePropertyEnum(ctx, names, n);
        }
        JS_FreeValue(ctx, global);
        JS_FreeValue(ctx, ns);
    }
    drain_jobs();
    return error.empty();
}

bool JsEngine::Impl::call(const char* name, int argc, JSValue* argv, bool* truthy) {
    if (truthy) *truthy = false;
    if (!error.empty()) return false;
    const std::string_view sync[] = { "on_paint", "on_size", "on_script_unload" };
    if (running > runningBase && !truthy && std::find(std::begin(sync), std::end(sync), name) == std::end(sync)) {
        Deferred d{ name, {} };
        for (int i = 0; i < argc; ++i) d.args.push_back(JS_DupValue(ctx, argv[i]));
        deferred.push_back(std::move(d));
        return false;
    }
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue fn = JS_GetPropertyStr(ctx, global, name);
    bool called = false;
    if (JS_IsFunction(ctx, fn)) {
        called = true;
        JSValue r;
        {
            Timed timed(*this, name);
            Budget b(*this);
            r = JS_Call(ctx, fn, JS_UNDEFINED, argc, argv);
        }
        if (JS_IsException(r)) report_exception();
        else {
            if (truthy) *truthy = JS_ToBool(ctx, r) > 0;
            JS_FreeValue(ctx, r);
            drain_jobs();
        }
    }
    JS_FreeValue(ctx, fn);
    JS_FreeValue(ctx, global);
    return called && error.empty();
}

void JsEngine::Impl::report_exception() {
    JSValue ex = JS_GetException(ctx);
    std::string msg = to_string(ctx, ex);
    if (JS_IsObject(ex)) {
        JSValue stack = JS_GetPropertyStr(ctx, ex, "stack");
        if (JS_IsString(stack)) {
            const std::string s = to_string(ctx, stack);
            if (!s.empty()) msg += "\n" + s;
        }
        JS_FreeValue(ctx, stack);
    }
    JS_FreeValue(ctx, ex);
    if (msg.find("interrupted") != std::string::npos)
        msg = "script took longer than " + std::to_string(budgetMs / 1000) + " s and was stopped\n" + msg;
    fail(msg);
}

void JsEngine::Impl::fail(const std::string& msg) {
    error = msg.empty() ? std::string("unknown error") : msg;
    while (!error.empty() && error.back() == '\n') error.pop_back();
    host.console("error: " + error);
    flush_properties();
    free_timers();
    host.repaint();
}

JSValue JsEngine::Impl::request_albums(bool artists) {
    JSValue funcs[2];
    JSValue promise = JS_NewPromiseCapability(ctx, funcs);
    if (JS_IsException(promise)) return promise;
    const int id = nextPending++;
    pending[id] = Pending{ funcs[0], funcs[1], artists };
    std::shared_ptr<bool> token = alive;
    Impl* self = this;
    host.navidrome_albums([token, self, id](std::vector<LibraryAlbum> albums, std::string err) {
        if (*token) self->settle(id, albums, err);
    });
    return promise;
}

void JsEngine::Impl::settle(int id, const std::vector<LibraryAlbum>& albums, const std::string& err) {
    auto it = pending.find(id);
    if (it == pending.end()) return;
    Pending p = it->second;
    pending.erase(it);
    JSValue arg;
    JSValue fn = p.resolve;
    if (!err.empty()) {
        arg = JS_NewError(ctx);
        set_str(ctx, arg, "message", err);
        fn = p.reject;
    } else if (p.artists) {
        const auto list = library_artists(albums);
        arg = JS_NewArray(ctx);
        for (uint32_t i = 0; i < list.size(); ++i) JS_SetPropertyUint32(ctx, arg, i, artist_object(ctx, list[i]));
    } else {
        arg = JS_NewArray(ctx);
        for (uint32_t i = 0; i < albums.size(); ++i) JS_SetPropertyUint32(ctx, arg, i, album_object(ctx, albums[i]));
    }
    if (error.empty()) {
        JSValue r;
        {
            Budget b(*this);
            r = JS_Call(ctx, fn, JS_UNDEFINED, 1, &arg);
        }
        if (JS_IsException(r)) report_exception();
        else JS_FreeValue(ctx, r);
    }
    JS_FreeValue(ctx, arg);
    JS_FreeValue(ctx, p.resolve);
    JS_FreeValue(ctx, p.reject);
    drain_jobs();
}

void JsEngine::Impl::art_done(const TrackPtr& track, int artId, pui::gfx::ImagePtr image, const std::string& path) {
    JSValue args[4] = { new_handle(ctx, track), JS_NewInt32(ctx, artId), new_bitmap(ctx, image, path),
                        JS_NewStringLen(ctx, path.data(), path.size()) };
    call("on_get_album_art_done", 4, args);
    for (JSValue& v : args) JS_FreeValue(ctx, v);
}

void JsEngine::Impl::free_pending() {
    for (auto& [id, p] : pending) {
        JS_FreeValue(ctx, p.resolve);
        JS_FreeValue(ctx, p.reject);
    }
    pending.clear();
    for (auto& [id, p] : promises) {
        JS_FreeValue(ctx, p.first);
        JS_FreeValue(ctx, p.second);
    }
    promises.clear();
    for (auto& [id, fn] : progressFns) JS_FreeValue(ctx, fn);
    progressFns.clear();
}

JSValue JsEngine::Impl::new_promise(int& id) {
    JSValue funcs[2];
    JSValue promise = JS_NewPromiseCapability(ctx, funcs);
    if (JS_IsException(promise)) return promise;
    id = nextTask++;
    promises[id] = { funcs[0], funcs[1] };
    return promise;
}

void JsEngine::Impl::settle_promise(int id, JSValue value, bool ok) {
    auto it = promises.find(id);
    if (it == promises.end()) {
        JS_FreeValue(ctx, value);
        return;
    }
    const auto fns = it->second;
    promises.erase(it);
    if (error.empty()) {
        JSValue r;
        {
            Budget b(*this);
            r = JS_Call(ctx, ok ? fns.first : fns.second, JS_UNDEFINED, 1, &value);
        }
        if (JS_IsException(r)) report_exception();
        else JS_FreeValue(ctx, r);
    }
    JS_FreeValue(ctx, value);
    JS_FreeValue(ctx, fns.first);
    JS_FreeValue(ctx, fns.second);
    drain_jobs();
}

void JsEngine::Impl::image_loaded(int task, pui::gfx::ImagePtr image, const std::string& path) {
    JSValue args[3] = { JS_NewInt32(ctx, task), new_bitmap(ctx, image, path), new_string(ctx, path) };
    call("on_load_image_done", 3, args);
    for (JSValue& v : args) JS_FreeValue(ctx, v);
}

void JsEngine::Impl::free_timers() {
    for (auto& [id, t] : timers) {
        host.kill_timer(id);
        JS_FreeValue(ctx, t.fn);
    }
    timers.clear();
}

int JsEngine::Impl::add_timer(JSValueConst fn, int ms, bool repeat) {
    const int id = nextTimer++;
    timers[id] = Timer{ JS_DupValue(ctx, fn), repeat };
    host.set_timer(id, ms);
    return id;
}

void JsEngine::Impl::clear_timer(int id) {
    auto it = timers.find(id);
    if (it == timers.end()) return;
    host.kill_timer(id);
    JS_FreeValue(ctx, it->second.fn);
    timers.erase(it);
}

std::vector<LibraryArtist> library_artists(const std::vector<LibraryAlbum>& albums) {
    std::map<std::string, LibraryArtist> byKey;
    for (const auto& a : albums) {
        const std::string key = a.artistId.empty() ? "name:" + a.artist : a.artistId;
        LibraryArtist& r = byKey[key];
        if (r.name.empty()) {
            r.id = a.artistId;
            r.name = a.artist;
        }
        ++r.albumCount;
        r.songCount += a.songCount;
    }
    std::vector<LibraryArtist> out;
    for (auto& [k, v] : byKey) out.push_back(std::move(v));
    std::stable_sort(out.begin(), out.end(), [](const LibraryArtist& x, const LibraryArtist& y) { return lower_ascii(x.name) < lower_ascii(y.name); });
    return out;
}

std::string check_syntax(const std::string& source, const std::string& name) {
    JSRuntime* rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, kSyntaxCheckMemory);
    JSContext* ctx = JS_NewContext(rt);
    std::string err;
    const int type = is_module_source(source) ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL;
    JSValue r = JS_Eval(ctx, source.data(), source.size(), name.c_str(), type | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(r)) {
        JSValue ex = JS_GetException(ctx);
        err = to_string(ctx, ex);
        if (JS_IsObject(ex)) {
            JSValue stack = JS_GetPropertyStr(ctx, ex, "stack");
            const std::string s = JS_IsString(stack) ? to_string(ctx, stack) : std::string();
            JS_FreeValue(ctx, stack);
            const auto at = s.find(name + ":");
            if (at != std::string::npos) {
                const auto end = s.find_first_of(")\n", at);
                err += " (line " + s.substr(at + name.size() + 1, end == std::string::npos ? std::string::npos : end - at - name.size() - 1) + ")";
            }
        }
        JS_FreeValue(ctx, ex);
        if (type == JS_EVAL_TYPE_MODULE && err.rfind("ReferenceError: could not load module", 0) == 0) err.clear();
    } else {
        JS_FreeValue(ctx, r);
    }
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return err;
}

std::string check_properties(const std::string& json) {
    JSRuntime* rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, kSyntaxCheckMemory);
    JSContext* ctx = JS_NewContext(rt);
    std::string err;
    JSValue v = JS_ParseJSON(ctx, json.data(), json.size(), "properties");
    if (JS_IsException(v)) {
        JSValue ex = JS_GetException(ctx);
        err = to_string(ctx, ex);
        JS_FreeValue(ctx, ex);
    } else if (!JS_IsObject(v) || JS_IsArray(v)) {
        err = "Properties must be a JSON object: { \"name\": value, ... }";
    }
    JS_FreeValue(ctx, v);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return err;
}

TextPos text_pos(const std::string& utf8, std::size_t byteOffset) {
    TextPos p;
    const std::size_t end = std::min(byteOffset, utf8.size());
    for (std::size_t i = 0; i < end; ++i) {
        const unsigned char c = (unsigned char)utf8[i];
        if (c == '\n') {
            ++p.line;
            p.col = 1;
        } else if ((c & 0xC0) != 0x80) {
            ++p.col;
        }
    }
    return p;
}

int error_line(const std::string& message, const std::string& file) {
    auto number = [&](std::size_t at) {
        int n = 0;
        while (at < message.size() && std::isdigit((unsigned char)message[at])) n = n * 10 + (message[at++] - '0');
        return n;
    };
    if (const std::size_t at = message.find("(line "); at != std::string::npos)
        if (const int n = number(at + 6)) return n;
    if (file.empty()) return 0;
    for (std::size_t at = message.find(file + ":"); at != std::string::npos; at = message.find(file + ":", at + 1))
        if (const int n = number(at + file.size() + 1)) return n;
    return 0;
}

ErrorLocation error_location(const std::string& message, const std::string& mainFile, const std::vector<std::string>& files) {
    ErrorLocation best;
    std::size_t first = std::string::npos;
    for (const std::string& f : files) {
        if (f.empty()) continue;
        for (std::size_t at = message.find(f + ":"); at != std::string::npos && at < first; at = message.find(f + ":", at + 1)) {
            const std::size_t digits = at + f.size() + 1;
            if (digits < message.size() && std::isdigit((unsigned char)message[digits])) {
                first = at;
                best = { f, std::atoi(message.c_str() + digits) };
                break;
            }
        }
    }
    if (best.line > 0 && best.file != mainFile) return best;
    return { mainFile, error_line(message, mainFile) };
}

std::size_t line_start(const std::string& utf8, int line) {
    std::size_t at = 0;
    for (int n = 1; n < line && at < utf8.size(); ++n) {
        const std::size_t nl = utf8.find('\n', at);
        if (nl == std::string::npos) return utf8.size();
        at = nl + 1;
    }
    return std::min(at, utf8.size());
}

std::string editor_status(const TextPos& pos, const std::string& syntaxError, const std::string& applied) {
    std::string s = "Line " + std::to_string(pos.line) + ", col " + std::to_string(pos.col) + "   ";
    s += syntaxError.empty() ? std::string("Syntax OK") : syntaxError;
    if (!applied.empty()) s += "   \u00b7   " + applied;
    return s;
}

JsEngine::JsEngine(JsHost& host, int callBudgetMs) : m(std::make_unique<Impl>(host, callBudgetMs)) {}
JsEngine::~JsEngine() = default;

bool JsEngine::load(const std::string& source, const std::string& path) {
    m->dir = script_dir_of(path);
    if (!path.empty()) m->files.push_back(path);
    const ScriptHeader header = parse_header(source);
    if (!header.name.empty()) m->scriptName = header.name;
    if (!header.author.empty()) m->scriptAuthor = header.author;
    if (!header.version.empty()) m->scriptVersion = header.version;
    const bool jsp3 = is_jsp3_script(source, header), wsh = !jsp3 && is_wsh_script(source, header);
    if (jsp3) {
        m->dialect = "JScript Panel 3";
        if (!m->eval(kJsp3Prelude, "<jsp3>")) return false;
    } else if (wsh) {
        m->dialect = "WSH Panel Mod";
        std::string list;
        for (const std::string& f : header.features) {
            std::string token;
            for (const char c : f)
                if (std::isalnum((unsigned char)c) || c == '.' || c == '-') token += c;
            list += (list.empty() ? "'" : ", '") + token + "'";
        }
        if (!m->eval(std::string(kWshPrelude) + "([" + list + "]);", "<wsh>")) return false;
    }
    if (jsp3 || wsh) {
        const std::string component = jsp3 ? m->host.jsp3_path() : m->host.component_path(), profile = m->host.profile_path();
        for (const std::string& spec : header.imports) {
            const std::string name = jsp3 ? jsp3_import_name(spec) : spec;
            const std::string bundled = jsp3 ? m->host.bundled_import(name) : std::string();
            const std::string file = bundled.empty() ? fix_path(resolve_import(spec, m->dir, component, profile, m->host.foobar_path()))
                                                     : "<" + spec + ">";
            std::string text = bundled;
            if (bundled.empty() && !m->host.read_text_file(file, text)) {
                m->fail("@import \"" + spec + "\": can't read " + file +
                        (jsp3 && spec.find("%fb2k_component_path%") != std::string::npos
                             ? " (copy JScript Panel 3's helpers.txt and samples folder into " + component + ")"
                             : std::string()));
                return false;
            }
            if (bundled.empty()) m->files.push_back(file);
            m->includeDirs.push_back(script_dir_of(file));
            m->recordMissing = bundled.empty();
            const bool ok = m->eval(text, file);
            m->recordMissing = false;
            m->includeDirs.pop_back();
            if (!ok) return false;
            if (name == "lodash" && !m->eval(kLodashMixins, "<lodash mixins>")) return false;
        }
    }
    m->recordMissing = true;
    const std::string name = path.empty() ? std::string("<sample>") : path;
    if (is_module_source(source)) return m->eval_module(source, name);
    if (!m->eval(patch_theme_source(path, source), name)) return false;
    return !wsh || m->eval(source.find("WatchMetadb(") != std::string::npos ? "__jsp.wshReady(true);" : "__jsp.wshReady(false);", "<wsh>");
}

bool JsEngine::failed() const { return !m->error.empty(); }
const std::string& JsEngine::error() const { return m->error; }

ErrorReport JsEngine::error_report(const std::string& mainFile) const {
    const ErrorLocation at = error_location(m->error, mainFile, m->files);
    return ErrorReport{ at.file, at.line, m->error, m->missing };
}

void JsEngine::paint(Canvas& canvas) {
    const Rect all{ 0, 0, canvas.width(), canvas.height() };
    if (failed()) {
        paint_error(canvas, error_report(m->files.empty() ? std::string() : m->files.front()), ErrorAction::None);
        return;
    }
    if (!m->host.paint_backdrop(canvas)) canvas.fill_rect(all, kBackground);
    JSValue gr = JS_NewObjectClass(m->ctx, (int)g_grClass);
    auto* g = new Graphics;
    g->canvas = &canvas;
    JS_SetOpaque(gr, g);
    m->call("on_paint", 1, &gr);
    for (; g->clips > 0; --g->clips) canvas.pop_clip();
    g->canvas = nullptr;
    JS_FreeValue(m->ctx, gr);
    if (failed()) paint(canvas);
}

void JsEngine::resize(int w, int h) {
    if (w == m->w && h == m->h) return;
    m->w = w;
    m->h = h;
    JSValue args[2] = { JS_NewInt32(m->ctx, w), JS_NewInt32(m->ctx, h) };
    m->call("on_size", 2, args);
}

bool JsEngine::mouse(Mouse kind, int x, int y, unsigned mask) {
    static const char* const names[] = { "on_mouse_move",        "on_mouse_lbtn_down", "on_mouse_lbtn_up",
                                         "on_mouse_lbtn_dblclk", "on_mouse_rbtn_down", "on_mouse_rbtn_up",
                                         "on_mouse_leave",       "on_mouse_mbtn_down", "on_mouse_mbtn_up",
                                         "on_mouse_mbtn_dblclk", "on_mouse_rbtn_dblclk" };
    bool truthy = false;
    if (kind == Mouse::Leave) {
        m->call(names[(int)kind], 0, nullptr, &truthy);
        return truthy;
    }
    JSValue args[3] = { JS_NewInt32(m->ctx, x), JS_NewInt32(m->ctx, y), JS_NewInt32(m->ctx, (int)mask) };
    m->call(names[(int)kind], 3, args, &truthy);
    return truthy;
}

void JsEngine::drag(Drag kind, int x, int y, unsigned mask, DropAction& a) {
    static const char* const names[] = { "on_drag_enter", "on_drag_over", "on_drag_leave", "on_drag_drop" };
    if (kind == Drag::Leave) {
        m->call(names[(int)kind], 0, nullptr);
        return;
    }
    JSContext* ctx = m->ctx;
    JSValue action = JS_NewObject(ctx);
    set_int(ctx, action, "Effect", a.effect);
    set_int(ctx, action, "Playlist", a.playlist);
    set_int(ctx, action, "Base", a.base);
    JS_SetPropertyStr(ctx, action, "ToSelect", JS_NewBool(ctx, a.toSelect));
    set_str(ctx, action, "Text", a.text);
    JSValue args[4] = { JS_DupValue(ctx, action), JS_NewInt32(ctx, x), JS_NewInt32(ctx, y), JS_NewInt32(ctx, (int)mask) };
    m->call(names[(int)kind], 4, args);
    JS_FreeValue(ctx, args[0]);
    auto get_int = [&](const char* k, int& out) {
        JSValue v = JS_GetPropertyStr(ctx, action, k);
        int32_t n = 0;
        if (JS_ToInt32(ctx, &n, v) == 0) out = n;
        JS_FreeValue(ctx, v);
    };
    get_int("Effect", a.effect);
    get_int("Playlist", a.playlist);
    get_int("Base", a.base);
    JSValue sel = JS_GetPropertyStr(ctx, action, "ToSelect");
    a.toSelect = JS_ToBool(ctx, sel) > 0;
    JS_FreeValue(ctx, sel);
    JSValue text = JS_GetPropertyStr(ctx, action, "Text");
    a.text = to_string(ctx, text);
    JS_FreeValue(ctx, text);
    JS_FreeValue(ctx, action);
}

void JsEngine::wheel(int step, bool horizontal) {
    JSValue arg = JS_NewInt32(m->ctx, step);
    m->call(horizontal ? "on_mouse_wheel_h" : "on_mouse_wheel", 1, &arg);
}

bool JsEngine::key_down(int vk) {
    if (vk <= 0) return false;
    JSValue arg = JS_NewInt32(m->ctx, vk);
    bool truthy = false;
    m->call("on_key_down", 1, &arg, &truthy);
    return truthy;
}

void JsEngine::timer(int id) {
    auto it = m->timers.find(id);
    if (it == m->timers.end()) {
        m->host.kill_timer(id);
        return;
    }
    JSValue fn = JS_DupValue(m->ctx, it->second.fn);
    if (!it->second.repeat) m->clear_timer(id);
    if (m->error.empty()) {
        JSValue r;
        {
            Impl::Timed timed(*m, "timers");
            Impl::Budget b(*m);
            JSValue global = JS_GetGlobalObject(m->ctx);
            r = JS_Call(m->ctx, fn, global, 0, nullptr);
            JS_FreeValue(m->ctx, global);
        }
        if (JS_IsException(r)) m->report_exception();
        else {
            JS_FreeValue(m->ctx, r);
            m->drain_jobs();
        }
    }
    JS_FreeValue(m->ctx, fn);
}

void JsEngine::playback_new_track(const TrackPtr& track) {
    JSValue arg = new_handle(m->ctx, track);
    m->call("on_playback_new_track", 1, &arg);
    JS_FreeValue(m->ctx, arg);
}

void JsEngine::library_changed(LibraryChange kind, Tracks tracks) {
    static const char* const names[] = { "on_library_items_added", "on_library_items_removed", "on_library_items_changed" };
    JSValue arg = new_list(m->ctx, std::move(tracks));
    m->call(names[(int)kind], 1, &arg);
    JS_FreeValue(m->ctx, arg);
}

void JsEngine::playback_stop(int reason) {
    JSValue arg = JS_NewInt32(m->ctx, reason);
    m->call("on_playback_stop", 1, &arg);
}

void JsEngine::playback_pause(bool paused) {
    JSValue arg = JS_NewBool(m->ctx, paused);
    m->call("on_playback_pause", 1, &arg);
}

void JsEngine::playback_time(double t) {
    JSValue arg = JS_NewFloat64(m->ctx, t);
    m->call("on_playback_time", 1, &arg);
}

bool JsEngine::invoke(const char* name, const std::vector<Arg>& args) {
    JSContext* ctx = m->ctx;
    std::vector<JSValue> argv;
    argv.reserve(args.size());
    for (const Arg& a : args)
        argv.push_back(std::visit(
            [ctx](const auto& v) -> JSValue {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, int>) return JS_NewInt32(ctx, v);
                else if constexpr (std::is_same_v<T, double>) return JS_NewFloat64(ctx, v);
                else if constexpr (std::is_same_v<T, bool>) return JS_NewBool(ctx, v);
                else if constexpr (std::is_same_v<T, std::string>) return new_string(ctx, v);
                else if constexpr (std::is_same_v<T, TrackPtr>) return new_handle(ctx, v);
                else return new_list(ctx, v);
            },
            a));
    bool truthy = false;
    m->call(name, (int)argv.size(), argv.data(), &truthy);
    for (JSValue& v : argv) JS_FreeValue(ctx, v);
    return truthy;
}

bool JsEngine::in_modal() const { return m->modalDepth > 0; }

std::vector<std::string> JsEngine::completions(const std::string& path) {
    Impl& e = *m;
    std::vector<std::string> out;
    if (e.running > 0) return out;
    JSContext* ctx = e.ctx;
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue native = JS_GetPropertyStr(ctx, global, "__jsp");
    JSValue complete = JS_GetPropertyStr(ctx, native, "complete");
    JSValue arg = JS_NewStringLen(ctx, path.data(), path.size());
    JSValue r;
    {
        Impl::Budget b(e);
        r = JS_IsFunction(ctx, complete) ? JS_Call(ctx, complete, JS_UNDEFINED, 1, &arg) : JS_UNDEFINED;
    }
    if (JS_IsException(r)) JS_FreeValue(ctx, JS_GetException(ctx));
    else if (JS_IsArray(r)) {
        int64_t n = 0;
        JS_GetLength(ctx, r, &n);
        for (int64_t i = 0; i < n; ++i) {
            JSValue v = JS_GetPropertyInt64(ctx, r, i);
            out.push_back(to_string(ctx, v));
            JS_FreeValue(ctx, v);
        }
    }
    for (JSValue v : { r, arg, complete, native, global }) JS_FreeValue(ctx, v);
    return out;
}

std::string JsEngine::typings() {
    Impl& e = *m;
    if (e.running > 0) return {};
    JSContext* ctx = e.ctx;
    static const char code[] = "import * as ui from 'jsp:ui';\nglobalThis.__jspTypings = __jsp.typings(ui);\n";
    JSValue r;
    {
        Impl::Budget b(e);
        r = JS_Eval(ctx, code, sizeof code - 1, "<typings>", JS_EVAL_TYPE_MODULE);
    }
    if (JS_IsException(r)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return {};
    }
    JS_FreeValue(ctx, r);
    e.drain_jobs();
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue text = JS_GetPropertyStr(ctx, global, "__jspTypings");
    std::string out = JS_IsString(text) ? to_string(ctx, text) : std::string();
    JS_SetPropertyStr(ctx, global, "__jspTypings", JS_UNDEFINED);
    JS_FreeValue(ctx, text);
    JS_FreeValue(ctx, global);
    return out;
}

std::string api_typings() {
    struct NullHost : JsHost {
        void repaint() override {}
        void repaint_rect(const pui::gfx::Rect&) override {}
        void set_timer(int, int) override {}
        void kill_timer(int) override {}
        std::string titleformat(const std::string&) override { return {}; }
        bool is_playing() override { return false; }
        bool is_paused() override { return false; }
        double playback_time() override { return 0; }
        double playback_length() override { return 0; }
        void playback(Playback) override {}
        void console(const std::string&) override {}
        bool read_text_file(const std::string&, std::string&) override { return false; }
    } host;
    JsEngine engine(host);
    if (!engine.load("", "typings.js")) return {};
    return engine.typings();
}

std::string JsEngine::evaluate(const std::string& code) {
    Impl& e = *m;
    if (e.running > 0) return "busy: the script is running (a menu or dialog of its own is open)";
    JSContext* ctx = e.ctx;
    JSValue r;
    {
        Impl::Budget b(e);
        r = JS_Eval(ctx, code.c_str(), code.size(), "<console>", JS_EVAL_TYPE_GLOBAL);
    }
    std::string out;
    if (JS_IsException(r)) {
        JSValue ex = JS_GetException(ctx);
        out = "Uncaught " + to_string(ctx, ex);
        JS_FreeValue(ctx, ex);
    } else {
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue native = JS_GetPropertyStr(ctx, global, "__jsp");
        JSValue inspect = JS_GetPropertyStr(ctx, native, "inspect");
        JSValue text = JS_IsFunction(ctx, inspect) ? JS_Call(ctx, inspect, JS_UNDEFINED, 1, &r) : JS_DupValue(ctx, r);
        if (JS_IsException(text)) {
            JSValue ex = JS_GetException(ctx);
            out = to_string(ctx, r);
            JS_FreeValue(ctx, ex);
        } else {
            out = to_string(ctx, text);
        }
        JS_FreeValue(ctx, text);
        JS_FreeValue(ctx, inspect);
        JS_FreeValue(ctx, native);
        JS_FreeValue(ctx, global);
    }
    JS_FreeValue(ctx, r);
    if (e.error.empty()) e.drain_jobs();
    return out;
}

const std::vector<std::string>& JsEngine::source_files() const { return m->files; }

const std::map<int, MenuCommand>& JsEngine::menu_commands() const { return m->menuCommands; }

std::string JsEngine::package_path() const { return package_dir(m.get()).string(); }

std::string JsEngine::name() const { return panel_name(m.get()); }

std::vector<CallTiming> JsEngine::profile() const {
    std::vector<CallTiming> out;
    for (const auto& [name, t] : m->timings) out.push_back(t);
    std::sort(out.begin(), out.end(), [](const CallTiming& a, const CallTiming& b) { return a.totalMs > b.totalMs; });
    return out;
}

const std::vector<std::string>& JsEngine::missing_api() const { return m->missing; }
const std::string& JsEngine::dialect() const { return m->dialect; }

size_t JsEngine::memory_used() const {
    JSMemoryUsage u{};
    JS_ComputeMemoryUsage(m->rt, &u);
    return (size_t)u.malloc_size;
}

void JsEngine::skin_message(const std::string& name, const std::string& text) {
    JSValue info = JS_ParseJSON(m->ctx, text.data(), text.size(), "<skin>");
    if (JS_IsException(info)) {
        JS_FreeValue(m->ctx, JS_GetException(m->ctx));
        info = new_string(m->ctx, text);
    }
    JSValue args[2] = { new_string(m->ctx, name), info };
    m->call("on_notify_data", 2, args);
    for (JSValue& v : args) JS_FreeValue(m->ctx, v);
}

void JsEngine::notify_data(const std::string& name, const std::string& json, const std::vector<JsHost::NotifyItem>& items) {
    JSValue info = from_json(m->ctx, json);
    if (!items.empty()) {
        JSValue arr = JS_NewArray(m->ctx);
        for (uint32_t i = 0; i < items.size(); ++i)
            JS_SetPropertyUint32(m->ctx, arr, i, items[i].single && !items[i].tracks.empty() ? new_handle(m->ctx, items[i].tracks.front()) : new_list(m->ctx, items[i].tracks));
        JSValue global = JS_GetGlobalObject(m->ctx);
        JSValue native = JS_GetPropertyStr(m->ctx, global, "__jsp");
        JSValue fn = JS_GetPropertyStr(m->ctx, native, "unpack");
        JSValue args[2] = { info, arr };
        JSValue r = JS_IsFunction(m->ctx, fn) ? JS_Call(m->ctx, fn, JS_UNDEFINED, 2, args) : JS_DupValue(m->ctx, info);
        if (JS_IsException(r)) {
            JS_FreeValue(m->ctx, JS_GetException(m->ctx));
            r = JS_DupValue(m->ctx, info);
        }
        JS_FreeValue(m->ctx, info);
        info = r;
        JS_FreeValue(m->ctx, arr);
        JS_FreeValue(m->ctx, fn);
        JS_FreeValue(m->ctx, native);
        JS_FreeValue(m->ctx, global);
    }
    JSValue args[2] = { new_string(m->ctx, name), info };
    m->call("on_notify_data", 2, args);
    for (JSValue& v : args) JS_FreeValue(m->ctx, v);
}

void JsEngine::playback_starting(int cmd, bool paused) {
    JSValue args[2] = { JS_NewInt32(m->ctx, cmd), JS_NewBool(m->ctx, paused) };
    m->call("on_playback_starting", 2, args);
}

void clear_image_cache() { image_cache().clear(); }

}
