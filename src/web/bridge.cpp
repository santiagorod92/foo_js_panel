#include "bridge.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <set>
#include <thread>
#include <unordered_map>
#include <cstdlib>

namespace jsp::web {

namespace {

constexpr long long kSlowCallMs = 250;

struct Entry {
    SyncHandler sync;
    AsyncHandler async;
};

std::unordered_map<std::string, Entry>& registry() {
    static std::unordered_map<std::string, Entry> r;
    return r;
}

std::map<std::string, CallTiming>& timings() {
    static std::map<std::string, CallTiming> t;
    return t;
}

std::vector<void (*)()>& registrars() {
    static std::vector<void (*)()> r;
    return r;
}

Post& poster() {
    static Post p = [](Task t) { t(); };
    return p;
}

std::function<void(const std::string&)>& tracer() {
    static std::function<void(const std::string&)> t;
    return t;
}

struct Attached {
    WebWindow* window;
    std::set<std::string> events;
};

std::vector<Attached>& attached() {
    static std::vector<Attached> a;
    return a;
}

Json success_envelope(Json r) {
    if (!r.is_object()) return Json::object().set("success", true);
    if (!r.has("success")) r.set("success", true);
    return r;
}

template <class F>
Json guarded(F&& f) {
    try {
        return f();
    } catch (const Error& e) {
        return error_envelope(e);
    } catch (const std::exception& e) {
        return error_envelope("EXCEPTION", e.what());
    } catch (...) {
        return error_envelope("EXCEPTION", "unknown error");
    }
}

bool is_unreserved(unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~'; }

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}

void fail(std::string code, std::string message) { throw Error{ std::move(code), std::move(message) }; }

Call::Call(std::string window, Json params) : m_window(std::move(window)), m_params(params.is_object() ? std::move(params) : Json::object()) {}

bool Call::has(std::string_view key) const { return !m_params[key].is_null(); }

std::string Call::str(std::string_view key, const std::string& fallback) const {
    const Json& v = m_params[key];
    if (v.is_string()) return v.as_string();
    if (v.is_number()) {
        const double d = v.as_number();
        if (std::floor(d) == d && std::fabs(d) < 9e15) return std::to_string((long long)d);
        return std::to_string(d);
    }
    return fallback;
}

double Call::number(std::string_view key, double fallback) const {
    const Json& v = m_params[key];
    if (v.is_number()) return v.as_number();
    if (v.is_bool()) return v.as_bool() ? 1 : 0;
    if (v.is_string() && !v.as_string().empty()) {
        const char* text = v.as_string().c_str();
        char* end = nullptr;
        const double d = std::strtod(text, &end);
        if (end && end != text) return d;
    }
    return fallback;
}

long long Call::integer(std::string_view key, long long fallback) const {
    const double d = number(key, std::nan(""));
    return d == d ? (long long)d : fallback;
}

bool Call::flag(std::string_view key, bool fallback) const {
    const Json& v = m_params[key];
    if (v.is_bool()) return v.as_bool();
    if (v.is_number()) return v.as_number() != 0;
    return fallback;
}

const Json& Call::array(std::string_view key) const {
    static const Json empty = Json::array();
    const Json& v = m_params[key];
    return v.is_array() ? v : empty;
}

const Json& Call::object(std::string_view key) const {
    static const Json empty = Json::object();
    const Json& v = m_params[key];
    return v.is_object() ? v : empty;
}

std::string Call::required(std::string_view key) const {
    std::string s = str(key);
    if (s.empty()) fail("INVALID_PARAMS", std::string(key) + " is required");
    return s;
}

void def(const char* method, SyncHandler handler) { registry()[method] = Entry{ std::move(handler), nullptr }; }
void def_async(const char* method, AsyncHandler handler) { registry()[method] = Entry{ nullptr, std::move(handler) }; }
bool has_method(const std::string& method) { return registry().count(method) > 0; }

std::vector<std::string> method_names() {
    std::vector<std::string> names;
    for (const auto& [name, entry] : registry()) names.push_back(name);
    std::sort(names.begin(), names.end());
    return names;
}

Json error_envelope(const std::string& code, const std::string& message) {
    return Json::object().set("success", false).set("code", code.empty() ? "ERROR" : code).set("error", message);
}

Json error_envelope(const Error& e) { return error_envelope(e.code, e.message); }

void dispatch(const std::string& method, const Json& params, const std::string& window, Reply done) {
    auto it = registry().find(method);
    if (it == registry().end()) {
        trace("missing method " + method);
        done(error_envelope("METHOD_NOT_FOUND", method + " is not available"));
        return;
    }
    const Call call(window.empty() ? "main" : window, params);
    const Entry& e = it->second;
    const auto t0 = std::chrono::steady_clock::now();
    auto timed = [method, t0](const Json& r, const char* how) {
        const double exact = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const long long ms = (long long)exact;
        if (method.rfind("__", 0) != 0) {
            CallTiming& t = timings()[method];
            t.calls++;
            t.totalMs += exact;
            t.maxMs = std::max(t.maxMs, exact);
        }
        if (ms >= kSlowCallMs && method.rfind("__", 0) != 0) trace("slow " + std::string(how) + " " + method + ": " + std::to_string(ms) + " ms, " + std::to_string(r.dump().size() / 1024) + " KB");
    };
    if (e.sync) {
        Json r = guarded([&] { return success_envelope(e.sync(call)); });
        timed(r, "call");
        done(std::move(r));
        return;
    }
    auto replied = std::make_shared<bool>(false);
    Reply reply = [replied, done, timed](Json r) {
        post([replied, done, timed, r = std::move(r)]() mutable {
            if (*replied) return;
            *replied = true;
            timed(r, "reply");
            const bool failed = r.is_object() && r["success"].is_bool() && !r["success"].as_bool();
            done(failed ? std::move(r) : success_envelope(std::move(r)));
        });
    };
    Json early = guarded([&] {
        e.async(call, reply);
        return Json();
    });
    if (!early.is_null()) reply(std::move(early));
}

std::vector<CallTiming> call_timings() {
    std::vector<CallTiming> out;
    for (const auto& [name, t] : timings()) {
        out.push_back(t);
        out.back().name = name;
    }
    std::sort(out.begin(), out.end(), [](const CallTiming& a, const CallTiming& b) { return a.totalMs > b.totalMs; });
    return out;
}

Registrar::Registrar(void (*fn)()) { registrars().push_back(fn); }

void register_all() {
    static bool done = false;
    if (done) return;
    done = true;
    for (auto fn : registrars()) fn();
}

void set_post(Post p) { poster() = std::move(p); }
void post(Task task) { poster()(std::move(task)); }

void background(std::function<Json()> work, Reply reply) {
    std::thread([work = std::move(work), reply = std::move(reply)] { reply(guarded(work)); }).detach();
}

void set_trace(std::function<void(const std::string&)> t) { tracer() = std::move(t); }

void trace(const std::string& line) {
    if (tracer()) tracer()(line);
}

void attach(WebWindow* w) {
    if (!w || find_window(w->id)) return;
    attached().push_back({ w, {} });
}

void detach(WebWindow* w) {
    auto& a = attached();
    a.erase(std::remove_if(a.begin(), a.end(), [w](const Attached& x) { return x.window == w; }), a.end());
}

WebWindow* find_window(const std::string& id) {
    const std::string want = id.empty() ? "main" : id;
    for (const auto& a : attached())
        if (a.window->id == want) return a.window;
    return nullptr;
}

std::vector<WebWindow*> windows() {
    std::vector<WebWindow*> out;
    for (const auto& a : attached()) out.push_back(a.window);
    return out;
}

bool active() { return !attached().empty(); }

void subscribe(WebWindow* w, const std::string& event, bool on) {
    for (auto& a : attached())
        if (a.window == w) {
            if (on) a.events.insert(event);
            else a.events.erase(event);
        }
}

bool subscribed(const std::string& event) {
    for (const auto& a : attached())
        if (a.events.count(event)) return true;
    return false;
}

std::string emit_script(const std::string& event, const Json& payload) {
    return "window.__fb2kEmit&&window.__fb2kEmit(" + pui::mcp::json_quote(event) + "," + (payload.is_null() ? std::string("{}") : payload.dump()) + ")";
}

void emit_to(const std::string& window, const std::string& event, const Json& payload) {
    post([window, event, script = emit_script(event, payload)] {
        for (const auto& a : std::vector<Attached>(attached()))
            if ((window.empty() || a.window->id == window) && a.events.count(event)) a.window->run_script(script);
    });
}

void emit(const std::string& event, const Json& payload) { emit_to({}, event, payload); }

std::string bridge_script(std::string_view platform, std::string_view transport, const Json& gfInfo) {
    const bool gf = gfInfo.is_object();
    std::string js = "(() => {\n  if (window.fb2k || window.gf) return;\n";
    js += transport;
    js += R"JS(
  const fmt = (a) => { if (typeof a[0] === 'string' && a[0].includes('%c')) a = [a[0].replace(/%c/g, ''), ...a.slice(a[0].split('%c').length)]; return a.map((x) => x instanceof Error ? (x.stack || String(x)) : typeof x === 'object' ? (() => { try { return JSON.stringify(x); } catch { return String(x); } })() : String(x)).join(' '); };
  for (const level of ['log', 'warn', 'error']) { const orig = console[level]; console[level] = (...a) => { try { T.log(level, fmt(a)); } catch {} orig.apply(console, a); }; }
  addEventListener('error', (e) => T.log('error', `${e.message} @ ${e.filename}:${e.lineno}:${e.colno}`));
  addEventListener('unhandledrejection', (e) => T.log('error', 'unhandled rejection: ' + fmt([e.reason])));
  const listeners = new Map();
  const host = {
    invoke(method, params) { return T.call(String(method), params == null ? {} : params); },
    on(event, fn) {
      let set = listeners.get(event);
      if (!set) { set = new Set(); listeners.set(event, set); T.sub(event, true); }
      set.add(fn);
      return () => host.off(event, fn);
    },
    off(event, fn) {
      const set = listeners.get(event); if (!set) return;
      if (fn) set.delete(fn); else set.clear();
      if (!set.size) { listeners.delete(event); T.sub(event, false); }
    },
    platform: )JS";
    js += pui::mcp::json_quote(platform);
    js += R"JS(,
  };
  const sbl = new Set();
  if (!window.chrome) window.chrome = {};
  const wv = window.chrome.webview;
  if (!wv) window.chrome.webview = {
    addEventListener(t, f) { if (t === 'sharedbufferreceived') sbl.add(f); }, removeEventListener(t, f) { sbl.delete(f); }, releaseBuffer() {},
    dispatchEvent(ev) { if (ev && ev.type === 'sharedbufferreceived') for (const f of [...sbl]) { try { f(ev); } catch (e) { console.error(e); } } return true; },
  };
  else {
    const add = wv.addEventListener.bind(wv), remove = wv.removeEventListener.bind(wv);
    wv.addEventListener = (t, f, o) => t === 'sharedbufferreceived' ? void sbl.add(f) : add(t, f, o);
    wv.removeEventListener = (t, f, o) => t === 'sharedbufferreceived' ? void sbl.delete(f) : remove(t, f, o);
    const dispatch = wv.dispatchEvent ? wv.dispatchEvent.bind(wv) : null;
    wv.dispatchEvent = (ev) => {
      if (!ev || ev.type !== 'sharedbufferreceived') return dispatch ? dispatch(ev) : false;
      for (const f of [...sbl]) { try { f(ev); } catch (e) { console.error(e); } }
      return true;
    };
  }
  Object.defineProperty(window, '__fb2kInvoke', { value: (method, params) => host.invoke(method, params) });
  Object.defineProperty(window, '__fb2kEmit', { value(event, data) {
    const set = listeners.get(event); if (!set) return;
    for (const fn of [...set]) { try { fn(data); } catch (e) { console.error('[fb2k]', event, e); } }
  } });
  const buffer = (url) => fetch(url).then((r) => r.ok ? r.arrayBuffer() : null);
)JS";
    if (gf) {
        js += "  const info = Object.freeze(" + gfInfo.dump() + ");\n";
        js += R"JS(  const gf = {
    info,
    call(method, params) {
      return host.invoke('gf/' + method, params).then((r) => {
        if (r && r.success === false) { const e = new Error(r.error || r.code || 'failed'); e.code = r.code || 'ERROR'; throw e; }
        return r;
      });
    },
    cancellable(method, params) { const id = params && params.id; return { promise: gf.call(method, params), cancel: () => { host.invoke('gf/audio.cancelDecodePcm', { id }); } }; },
    on: (event, fn) => host.on(event, fn),
    off: (event, fn) => host.off(event, fn),
    onPcm(fn) { host.on('__gfpcm', ({ url, info: d }) => buffer(url).then((b) => { if (b) fn({ ...d, buffer: b, release() {} }); })); },
    onAudioStream(fn) {
      let ring = null, epoch = 0;
      host.on('__gfstream', ({ tag, session, seconds, channels, sampleRate, data }) => {
        const raw = atob(data), bytes = new Uint8Array(raw.length);
        for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
        const pcm = new Float32Array(bytes.buffer), frames = Math.floor(pcm.length / channels);
        if (!ring || ring.session !== session || ring.channels !== channels || ring.sampleRate !== sampleRate) {
          const cap = Math.max(4096, Math.ceil(seconds * sampleRate));
          const b = new ArrayBuffer((16 + cap * channels) * 4);
          ring = { session, channels, sampleRate, cap, u32: new Uint32Array(b, 0, 16), f32: new Float32Array(b), buffer: b };
          ring.u32[6] = cap;
          fn({ tag, channels, sampleRate, epoch: ++epoch, buffer: b });
        }
        const { u32, f32, cap } = ring;
        u32[7]++;
        const src = frames > cap ? pcm.subarray((frames - cap) * channels, frames * channels) : pcm.subarray(0, frames * channels);
        const n = src.length / channels, slot = u32[15], head = Math.min(n, cap - slot);
        f32.set(src.subarray(0, head * channels), 16 + slot * channels);
        if (n > head) f32.set(src.subarray(head * channels), 16);
        u32[15] = (slot + n) % cap; u32[8] = (u32[8] + frames) >>> 0; u32[7]++;
      });
    },
  };
  Object.defineProperty(window, 'gf', { value: Object.freeze(gf) });
  const regions = () => {
    const r = { drag: [], nodrag: [] };
    for (const st of document.querySelectorAll('style')) {
      const re = /([^{}]+)\{[^}]*app-region:\s*(no-drag|drag)/g;
      let m;
      while ((m = re.exec(st.textContent))) (m[2] === 'drag' ? r.drag : r.nodrag).push(m[1].trim());
    }
    return r;
  };
  addEventListener('mousedown', (e) => {
    if (e.button !== 0 || !(e.target instanceof Element)) return;
    const r = regions();
    if (!r.drag.length || (r.nodrag.length && e.target.closest(r.nodrag.join(','))) || !e.target.closest(r.drag.join(','))) return;
    e.preventDefault();
    host.invoke('__window.drag', { double: e.detail === 2 });
  }, true);
  if (host.platform === 'macos') {
    const css = document.createElement('style');
    css.textContent = 'html.platform-mac #caption { display: none !important; } html.platform-mac:not(.mac-fullscreen) body:not(.native-frame):not(.fullscreen) #titlebar { padding-left: 80px; }';
    document.documentElement.appendChild(css);
    let band = -1;
    const report = () => {
      const r = regions();
      let h = 0;
      for (const el of r.drag.length ? document.querySelectorAll(r.drag.join(',')) : []) {
        const b = el.getBoundingClientRect();
        if (b.top <= 1 && b.height > 0) h = Math.max(h, b.height);
      }
      if (h !== band) { band = h; host.invoke('__window.chrome', { height: h }); }
    };
    addEventListener('resize', report);
    new MutationObserver(report).observe(document.documentElement, { attributes: true, subtree: true, attributeFilter: ['class', 'style'] });
    addEventListener('DOMContentLoaded', report);
  }
)JS";
    } else {
        js += R"JS(  Object.defineProperty(window, 'fb2k', { value: Object.freeze(host) });
  host.on('__sharedbuffer', ({ url, info }) => { buffer(url).then((ab) => { if (!ab) return; const ev = { additionalData: info, getBuffer: () => ab }; for (const f of sbl) { try { f(ev); } catch (e) { console.error(e); } } }); });
)JS";
    }
    js += R"JS(  if (host.platform === 'macos') {
    const asCtrl = (e) => { if (e.metaKey && !e.ctrlKey) Object.defineProperty(e, 'ctrlKey', { value: true }); };
    for (const type of ['keydown', 'keyup', 'keypress', 'mousedown', 'mouseup', 'click', 'dblclick', 'pointerdown', 'pointerup', 'wheel']) addEventListener(type, asCtrl, true);
    const ro = window.ResizeObserver && ResizeObserver.prototype, observe = ro && ro.observe;
    if (observe) ro.observe = function (target, options) {
      try { return observe.call(this, target, options); }
      catch (e) { if (!options || options.box !== 'device-pixel-content-box') throw e; return observe.call(this, target, { ...options, box: 'content-box' }); }
    };
  }
  const mark = () => document.documentElement.classList.add('platform-' + (host.platform === 'macos' ? 'mac' : host.platform));
  if (document.documentElement) mark();
  else new MutationObserver((_, o) => { if (document.documentElement) { o.disconnect(); mark(); } }).observe(document, { childList: true });
})();)JS";
    return js;
}

std::string eval_script(long long id, const std::string& code, bool expression) {
    const std::string body = expression ? "(async () => (" + code + "\n))()" : "(async () => {\n" + code + "\n})()";
    return "(async () => { const send = (r) => window.__fb2kInvoke && window.__fb2kInvoke('__mcp.result', Object.assign({ id: " + std::to_string(id) +
           " }, r));\n"
           "const show = (v) => { if (v === undefined) return 'undefined'; if (typeof Element !== 'undefined' && v instanceof Element) return v.outerHTML.slice(0, 8000);"
           " try { const s = JSON.stringify(v, null, 2); return s === undefined ? String(v) : s; } catch { return String(v); } };\n"
           "try { const v = await " +
           body + ";\nsend({ value: show(v) }); } catch (e) { const head = String(e), stack = e && e.stack ? String(e.stack) : ''; send({ error: stack.startsWith(head) ? stack : stack ? head + '\\n' + stack : head }); } })()";
}

namespace {

std::deque<ConsoleLine>& console_lines() {
    static std::deque<ConsoleLine> lines;
    return lines;
}
unsigned long long g_consoleSeq = 0;
constexpr std::size_t kConsoleLines = 500;

}

void console_push(const std::string& window, const std::string& level, const std::string& text) {
    auto& lines = console_lines();
    lines.push_back({ ++g_consoleSeq, window, level, text });
    while (lines.size() > kConsoleLines) lines.pop_front();
}

std::vector<ConsoleLine> console_since(unsigned long long& seen) {
    std::vector<ConsoleLine> out;
    for (const auto& l : console_lines())
        if (l.seq > seen) out.push_back(l);
    seen = g_consoleSeq;
    return out;
}

std::string mime_for(std::string_view path) {
    static const std::pair<const char*, const char*> types[] = {
        { "html", "text/html; charset=utf-8" },  { "htm", "text/html; charset=utf-8" },  { "js", "text/javascript; charset=utf-8" },
        { "mjs", "text/javascript; charset=utf-8" }, { "css", "text/css; charset=utf-8" }, { "json", "application/json; charset=utf-8" },
        { "svg", "image/svg+xml" },              { "png", "image/png" },                { "jpg", "image/jpeg" },
        { "jpeg", "image/jpeg" },                { "webp", "image/webp" },              { "gif", "image/gif" },
        { "ico", "image/x-icon" },               { "woff2", "font/woff2" },             { "woff", "font/woff" },
        { "ttf", "font/ttf" },                   { "otf", "font/otf" },                 { "wasm", "application/wasm" },
        { "txt", "text/plain; charset=utf-8" },  { "md", "text/plain; charset=utf-8" }, { "mp3", "audio/mpeg" },
        { "ogg", "audio/ogg" },                  { "wav", "audio/wav" },                { "mp4", "video/mp4" },
        { "webm", "video/webm" },
    };
    const auto slash = path.find_last_of("/\\");
    const auto dot = path.rfind('.');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) return "application/octet-stream";
    const std::string ext = lower(path.substr(dot + 1));
    for (const auto& [e, m] : types)
        if (ext == e) return m;
    return "application/octet-stream";
}

bool resolve_page(const std::string& root, std::string_view urlPath, std::string& out) {
    std::string rel = percent_decode(urlPath);
    std::replace(rel.begin(), rel.end(), '\\', '/');
    if (rel.empty() || rel == "/") rel = "/index.html";
    std::vector<std::string> parts;
    std::size_t i = 0;
    while (i <= rel.size()) {
        const std::size_t j = std::min(rel.find('/', i), rel.size());
        const std::string part = rel.substr(i, j - i);
        if (part == "..") return false;
        if (!part.empty() && part != ".") {
            if (part.find(':') != std::string::npos || part.find('\0') != std::string::npos) return false;
            parts.push_back(part);
        }
        i = j + 1;
    }
    if (parts.empty()) return false;
    out = root;
    while (!out.empty() && (out.back() == '/' || out.back() == '\\')) out.pop_back();
    for (const auto& p : parts) out += "/" + p;
    return true;
}

std::string percent_decode(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const int a = hex_value(s[i + 1]), b = hex_value(s[i + 2]);
            if (a >= 0 && b >= 0) {
                out += (char)(a * 16 + b);
                i += 2;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

std::string percent_encode(std::string_view s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (is_unreserved(c)) out += (char)c;
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string url_path(std::string_view url) {
    std::size_t start = url.find("://");
    start = start == std::string_view::npos ? 0 : url.find('/', start + 3);
    if (start == std::string_view::npos) return "/";
    const std::size_t end = url.find_first_of("?#", start);
    return std::string(url.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
}

std::map<std::string, std::string> url_query(std::string_view url) {
    std::map<std::string, std::string> out;
    const std::size_t q = url.find('?');
    if (q == std::string_view::npos) return out;
    std::string_view rest = url.substr(q + 1);
    const std::size_t hash = rest.find('#');
    if (hash != std::string_view::npos) rest = rest.substr(0, hash);
    while (!rest.empty()) {
        const std::size_t amp = rest.find('&');
        const std::string_view pair = rest.substr(0, amp);
        const std::size_t eq = pair.find('=');
        std::string text(pair);
        std::replace(text.begin(), text.end(), '+', ' ');
        if (!text.empty()) out[percent_decode(std::string_view(text).substr(0, eq))] = eq == std::string_view::npos ? std::string() : percent_decode(std::string_view(text).substr(eq + 1));
        if (amp == std::string_view::npos) break;
        rest = rest.substr(amp + 1);
    }
    return out;
}

std::string base64_decode(std::string_view s) {
    if (s.rfind("base64:", 0) == 0) s = s.substr(7);
    const std::size_t comma = s.rfind(";base64,");
    if (s.rfind("data:", 0) == 0 && comma != std::string_view::npos) s = s.substr(comma + 8);
    std::string out;
    unsigned buf = 0;
    int bits = 0;
    for (char c : s) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+' || c == '-') v = 62;
        else if (c == '/' || c == '_') v = 63;
        else if (c == '=') break;
        else continue;
        buf = (buf << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += (char)((buf >> bits) & 0xFF);
        }
    }
    return out;
}

std::string sniff_image_mime(std::string_view b) {
    auto at = [&](std::size_t i) { return (unsigned char)b[i]; };
    if (b.size() >= 3 && at(0) == 0xFF && at(1) == 0xD8) return "image/jpeg";
    if (b.size() >= 8 && at(0) == 0x89 && b.substr(1, 3) == "PNG") return "image/png";
    if (b.size() >= 6 && b.substr(0, 3) == "GIF") return "image/gif";
    if (b.size() >= 12 && b.substr(0, 4) == "RIFF" && b.substr(8, 4) == "WEBP") return "image/webp";
    if (b.size() >= 2 && b.substr(0, 2) == "BM") return "image/bmp";
    return "application/octet-stream";
}

bool looks_synced(std::string_view lyrics) {
    std::size_t i = 0;
    while (i < lyrics.size()) {
        std::size_t j = i;
        while (j < lyrics.size() && (lyrics[j] == ' ' || lyrics[j] == '\t')) ++j;
        if (j < lyrics.size() && lyrics[j] == '[') {
            std::size_t k = j + 1, digits = 0;
            while (k < lyrics.size() && std::isdigit((unsigned char)lyrics[k])) ++k, ++digits;
            if (digits >= 1 && digits <= 3 && k + 2 < lyrics.size() && lyrics[k] == ':' && std::isdigit((unsigned char)lyrics[k + 1]) &&
                std::isdigit((unsigned char)lyrics[k + 2])) {
                k += 3;
                if (k < lyrics.size() && (lyrics[k] == '.' || lyrics[k] == ':')) {
                    std::size_t frac = 0;
                    ++k;
                    while (k < lyrics.size() && std::isdigit((unsigned char)lyrics[k])) ++k, ++frac;
                    if (frac >= 1 && frac <= 3 && k < lyrics.size() && lyrics[k] == ']') return true;
                } else if (k < lyrics.size() && lyrics[k] == ']') {
                    return true;
                }
            }
        }
        const std::size_t nl = lyrics.find('\n', i);
        if (nl == std::string_view::npos) break;
        i = nl + 1;
    }
    return false;
}

double volume_percent(float db) {
    if (db <= -100) return 0;
    return std::round(std::pow(10.0, db / 20.0) * 1000.0) / 10.0;
}

float volume_db(double percent) {
    if (percent <= 0) return -100;
    if (percent >= 100) return 0;
    return (float)std::max(-100.0, 20.0 * std::log10(percent / 100.0));
}

std::string playback_order_name(std::string_view fb2kName, std::size_t index) {
    static const char* fallback[] = { "default", "repeat-playlist", "repeat-track", "random", "shuffle-tracks", "shuffle-albums", "shuffle-folders" };
    const std::string n = lower(fb2kName);
    if (!n.empty()) {
        if (n == "default") return "default";
        if (icontains(n, "repeat") && icontains(n, "playlist")) return "repeat-playlist";
        if (icontains(n, "repeat")) return "repeat-track";
        if (n == "random") return "random";
        if (icontains(n, "album")) return "shuffle-albums";
        if (icontains(n, "folder") || icontains(n, "directories")) return "shuffle-folders";
        if (icontains(n, "shuffle")) return "shuffle-tracks";
    }
    return index < std::size(fallback) ? fallback[index] : "default";
}

std::vector<float> resample(const std::vector<float>& in, unsigned from, unsigned to) {
    if (from == to || in.empty() || !from || !to) return in;
    const double ratio = (double)from / to;
    std::vector<float> src = in;
    const int w = ratio > 1 ? (int)std::floor(ratio) : 1;
    if (w > 1) {
        std::vector<float> lp(src.size());
        double acc = 0;
        for (std::size_t i = 0; i < src.size(); i++) {
            acc += src[i];
            if (i >= (std::size_t)w) acc -= src[i - w];
            lp[i] = (float)(acc / (double)std::min<std::size_t>(i + 1, w));
        }
        src.swap(lp);
    }
    const std::size_t n = (std::size_t)std::floor(src.size() / ratio);
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; i++) {
        const double p = i * ratio;
        const std::size_t a = std::min(src.size() - 1, (std::size_t)p);
        const double f = p - a;
        const float x = src[a], y = a + 1 < src.size() ? src[a + 1] : x;
        out[i] = (float)(x + (y - x) * f);
    }
    return out;
}

Json waveform_points(const std::vector<float>& values, bool isSigned, bool db, double& maxAmplitude) {
    maxAmplitude = 0;
    for (float v : values) maxAmplitude = std::max(maxAmplitude, (double)std::fabs(v));
    Json out = Json::array();
    for (float v : values) {
        double x = maxAmplitude > 0 ? v / maxAmplitude : 0;
        if (!isSigned && db) x = x > 0 ? std::clamp((20 * std::log10(x) + 60) / 60, 0.0, 1.0) : 0;
        out.push(std::round(x * 10000) / 10000);
    }
    return out;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}

bool icontains(std::string_view hay, std::string_view needle) { return lower(hay).find(lower(needle)) != std::string::npos; }

std::string expand_path_vars(std::string path, const std::map<std::string, std::string>& vars) {
    if (path.find('%') == std::string::npos) return path;
    for (const auto& [key, value] : vars) {
        std::size_t at = 0;
        while ((at = lower(path).find(lower(key), at)) != std::string::npos) {
            path.replace(at, key.size(), value);
            at += value.size();
        }
    }
    return path;
}

std::uint64_t fnv1a(std::string_view bytes) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : bytes) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string migrate_page(const std::string& sendJs) {
    return "<!doctype html><meta charset=utf-8><script>(() => { const d = {}; try { for (let i = 0; i < localStorage.length; i++) { const k = localStorage.key(i); "
           "d[k] = localStorage.getItem(k); } } catch (e) {} const s = JSON.stringify(d); " + sendJs + " })();</script>";
}

std::string restore_script(const Json& items, const std::string& origin) {
    return "if (window === window.top && location.origin === " + Json(origin).dump() + ") (() => { const d = " + items.dump() +
           "; for (const k of Object.keys(d)) { try { if (localStorage.getItem(k) === null) localStorage.setItem(k, d[k]); } catch (e) {} } })();";
}

bool ico_pick(std::string_view b, int size, std::size_t& offset, std::size_t& length) {
    auto u16 = [&](std::size_t o) { return (unsigned)(unsigned char)b[o] | ((unsigned)(unsigned char)b[o + 1] << 8); };
    auto u32 = [&](std::size_t o) { return (std::size_t)u16(o) | ((std::size_t)u16(o + 2) << 16); };
    if (b.size() < 6 || u16(0) != 0 || u16(2) != 1) return false;
    const unsigned n = u16(4);
    int best = -1, bestW = 0;
    for (unsigned i = 0; i < n && 6 + 16 * (std::size_t)(i + 1) <= b.size(); i++) {
        int w = (unsigned char)b[6 + 16 * i];
        if (!w) w = 256;
        const bool better = best < 0 || (bestW < size ? w > bestW : (w >= size && w < bestW));
        if (better) best = (int)i, bestW = w;
    }
    if (best < 0) return false;
    const std::size_t e = 6 + 16 * (std::size_t)best;
    length = u32(e + 8);
    offset = u32(e + 12);
    return length > 0 && offset <= b.size() && length <= b.size() - offset;
}

unsigned shortcut_code(unsigned vk, bool ctrl, bool alt, bool shift, bool win) {
    unsigned code = vk & 0xFF;
    if (shift) code |= 0x100;
    if (ctrl) code |= 0x200;
    if (alt) code |= 0x400;
    if (win) code |= 0x800;
    return code;
}

}
