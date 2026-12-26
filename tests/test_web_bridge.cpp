#include "test.h"
#include "core/waveform.h"
#include "web/bridge.h"

#include <algorithm>
#include <cmath>
#include <thread>

using namespace jsp::web;

namespace {

struct FakeWindow final : WebWindow {
    std::vector<std::string> scripts;
    explicit FakeWindow(std::string wid) { id = std::move(wid); }
    void run_script(const std::string& js) override { scripts.push_back(js); }
    WindowState state() override { return {}; }
    void set_bounds(const Rect&) override {}
    Rect set_min_size(double w, double h) override { return { 0, 0, w, h }; }
    void set_frameless(bool on) override { frameless = on; }
    void minimize() override {}
    void maximize() override {}
    void restore() override {}
    void close() override {}
    void focus() override {}
    void set_title(const std::string&) override {}
    std::string title() override { return {}; }
    void start_drag() override {}
    void set_fullscreen(bool) override {}
    void set_always_on_top(bool) override {}
    void set_drag_regions(std::vector<Rect>, bool) override {}
    void reload() override {}
    Json drop() override { return Json::object(); }
};

Json parsed(const std::string& text) {
    Json j;
    CHECK(Json::parse(text, j));
    return j;
}

Json call(const std::string& method, const std::string& params = "{}") {
    Json out;
    dispatch(method, parsed(params), "main", [&](Json r) { out = std::move(r); });
    return out;
}

}

TEST("web bridge: a sync handler's object gets success:true, a thrown Error becomes an error envelope") {
    def("test.echo", [](const Call& c) { return Json::object().set("got", c.str("text")).set("n", c.integer("n", 7)); });
    def("test.fails", [](const Call& c) -> Json { fail("INVALID_PARAMS", c.required("missing")); });
    def("test.nothing", [](const Call&) { return Json(); });
    const Json ok = call("test.echo", R"({"text":"hi","n":"12"})");
    CHECK_EQ(ok["success"].as_bool(), true);
    CHECK_EQ(ok["got"].as_string(), std::string("hi"));
    CHECK_EQ(ok["n"].as_number(), 12.0);
    const Json bad = call("test.fails");
    CHECK_EQ(bad["success"].as_bool(true), false);
    CHECK_EQ(bad["code"].as_string(), std::string("INVALID_PARAMS"));
    CHECK_EQ(bad["error"].as_string(), std::string("missing is required"));
    CHECK_EQ(call("test.nothing")["success"].as_bool(), true);
    const Json missing = call("test.unknown");
    CHECK_EQ(missing["code"].as_string(), std::string("METHOD_NOT_FOUND"));
}

TEST("web bridge: async replies go through post once, an early throw is the reply, an error reply keeps success:false") {
    std::vector<Task> queued;
    set_post([&](Task t) { queued.push_back(std::move(t)); });
    def_async("test.later", [](const Call& c, Reply reply) {
        reply(Json::object().set("window", c.window()));
        reply(Json::object().set("second", true));
    });
    def_async("test.refuses", [](const Call&, Reply) { fail("NOT_FOUND", "nope"); });
    def_async("test.errs", [](const Call&, Reply reply) { reply(error_envelope("LOCKED", "locked")); });
    std::vector<Json> got;
    dispatch("test.later", Json::object(), "popup-1", [&](Json r) { got.push_back(std::move(r)); });
    dispatch("test.refuses", Json::object(), "", [&](Json r) { got.push_back(std::move(r)); });
    dispatch("test.errs", Json::object(), "", [&](Json r) { got.push_back(std::move(r)); });
    CHECK(got.empty());
    for (auto& t : queued) t();
    set_post([](Task t) { t(); });
    CHECK_EQ(got.size(), (size_t)3);
    CHECK_EQ(got[0]["window"].as_string(), std::string("popup-1"));
    CHECK_EQ(got[0]["success"].as_bool(), true);
    CHECK(!got[0].has("second"));
    CHECK_EQ(got[1]["code"].as_string(), std::string("NOT_FOUND"));
    CHECK_EQ(got[2]["success"].as_bool(true), false);
    CHECK_EQ(got[2]["code"].as_string(), std::string("LOCKED"));
}

TEST("web bridge: every call is timed per method, internal __ methods are not, slowest total first") {
    def("test.timedFast", [](const Call&) { return Json::object(); });
    def("test.timedSlow", [](const Call&) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return Json::object();
    });
    def("__test.internal", [](const Call&) { return Json::object(); });
    for (int i = 0; i < 3; ++i) dispatch("test.timedFast", Json::object(), "", [](Json) {});
    dispatch("test.timedSlow", Json::object(), "", [](Json) {});
    dispatch("__test.internal", Json::object(), "", [](Json) {});
    const auto timings = call_timings();
    const auto find = [&](const std::string& name) { return std::find_if(timings.begin(), timings.end(), [&](const jsp::CallTiming& t) { return t.name == name; }); };
    CHECK(find("test.timedFast") != timings.end());
    CHECK_EQ(find("test.timedFast")->calls, 3LL);
    CHECK(find("test.timedSlow")->maxMs >= 5.0);
    CHECK(find("test.timedSlow") < find("test.timedFast"));
    CHECK(find("__test.internal") == timings.end());
}

TEST("web bridge: Call reads numbers from strings, flags from numbers and falls back on wrong types") {
    const Call c("main", parsed(R"({"a":"3.5","b":1,"c":"x","d":[1,2],"e":{"k":1},"f":null})"));
    CHECK_EQ(c.number("a"), 3.5);
    CHECK_EQ(c.flag("b"), true);
    CHECK_EQ(c.integer("c", 9), 9LL);
    CHECK_EQ(c.array("d").items().size(), (size_t)2);
    CHECK_EQ(c.array("e").items().size(), (size_t)0);
    CHECK(c.object("e").has("k"));
    CHECK(!c.has("f"));
    CHECK_EQ(c.str("b"), std::string("1"));
    const Call notObject("main", Json::array());
    CHECK(notObject.params().is_object());
}

TEST("web bridge: emit reaches only windows subscribed to the event, emit_to only the named one") {
    FakeWindow main("main"), popup("popup-1");
    attach(&main);
    attach(&popup);
    CHECK(active());
    CHECK(find_window("") == &main);
    subscribe(&main, "playback:time", true);
    subscribe(&popup, "playback:time", true);
    subscribe(&popup, "other", true);
    CHECK(subscribed("other"));
    emit("playback:time", Json::object().set("position", 1.5));
    CHECK_EQ(main.scripts.size(), (size_t)1);
    CHECK_EQ(popup.scripts.size(), (size_t)1);
    CHECK_EQ(main.scripts[0], std::string("window.__fb2kEmit&&window.__fb2kEmit(\"playback:time\",{\"position\":1.5})"));
    emit_to("popup-1", "playback:time", Json());
    CHECK_EQ(main.scripts.size(), (size_t)1);
    CHECK_EQ(popup.scripts.back(), std::string("window.__fb2kEmit&&window.__fb2kEmit(\"playback:time\",{})"));
    subscribe(&popup, "other", false);
    CHECK(!subscribed("other"));
    emit("nobody", Json::object());
    CHECK_EQ(main.scripts.size() + popup.scripts.size(), (size_t)3);
    detach(&main);
    detach(&popup);
    CHECK(!active());
}

TEST("web bridge: theme paths stay inside the template, decoded, with index.html for the root") {
    std::string out;
    CHECK(resolve_page("/t/gatefold", "/", out));
    CHECK_EQ(out, std::string("/t/gatefold/index.html"));
    CHECK(resolve_page("/t/gatefold/", "/js/app%20x.js", out));
    CHECK_EQ(out, std::string("/t/gatefold/js/app x.js"));
    CHECK(resolve_page("/t/g", "/a+b/./c.css", out));
    CHECK_EQ(out, std::string("/t/g/a+b/c.css"));
    CHECK(!resolve_page("/t/g", "/../secret", out));
    CHECK(!resolve_page("/t/g", "/js/%2e%2e/%2e%2e/x", out));
    CHECK(!resolve_page("/t/g", "/js\\..\\..\\x", out));
    CHECK(!resolve_page("/t/g", "/C:/Windows/win.ini", out));
    CHECK_EQ(url_path("webui://app/js/a.js?v=2#x"), std::string("/js/a.js"));
    CHECK_EQ(url_path("webui://app"), std::string("/"));
}

TEST("web bridge: artwork URLs round-trip a path through percent-encoding and the query parser") {
    const std::string path = "/Music/Ünïcode & co/01 a+b.flac|subsong:2";
    const std::string url = "fb2k://artwork/?path=" + percent_encode(path) + "&type=front&maxSize=300";
    auto q = url_query(url);
    CHECK_EQ(q["path"], path);
    CHECK_EQ(q["type"], std::string("front"));
    CHECK_EQ(q["maxSize"], std::string("300"));
    auto plus = url_query("x://h/?a=1+2&b");
    CHECK_EQ(plus["a"], std::string("1 2"));
    CHECK(plus.count("b"));
    CHECK_EQ(percent_decode("%zz%4"), std::string("%zz%4"));
}

TEST("web bridge: base64 decoding takes data URLs, base64: prefixes, URL-safe letters and stops at padding") {
    CHECK_EQ(base64_decode("aGVsbG8="), std::string("hello"));
    CHECK_EQ(base64_decode("base64:aGVsbG8"), std::string("hello"));
    CHECK_EQ(base64_decode("data:image/png;base64,aGk="), std::string("hi"));
    CHECK_EQ(base64_decode("aG Vs\nbG8"), std::string("hello"));
    CHECK_EQ(base64_decode("-_8="), std::string("\xfb\xff", 2));
}

TEST("web bridge: image sniffing, mime types and synced lyrics detection") {
    CHECK_EQ(sniff_image_mime(std::string("\xFF\xD8\xFF\xE0", 4)), std::string("image/jpeg"));
    CHECK_EQ(sniff_image_mime(std::string("\x89PNG\r\n\x1a\n", 8)), std::string("image/png"));
    CHECK_EQ(sniff_image_mime("RIFF....WEBPVP8 "), std::string("image/webp"));
    CHECK_EQ(sniff_image_mime("??"), std::string("application/octet-stream"));
    CHECK_EQ(mime_for("/a/b/APP.JS"), std::string("text/javascript; charset=utf-8"));
    CHECK_EQ(mime_for("/a.b/noext"), std::string("application/octet-stream"));
    CHECK_EQ(mime_for("font.woff2"), std::string("font/woff2"));
    CHECK(looks_synced("intro\n  [01:02.34]line"));
    CHECK(looks_synced("[123:45]x"));
    CHECK(!looks_synced("[ar:Artist]\nplain text"));
    CHECK(!looks_synced("[1:2]"));
}

TEST("web bridge: volume percent and dB convert both ways, playback orders get stable names") {
    CHECK_EQ(volume_percent(0), 100.0);
    CHECK_EQ(volume_percent(-100), 0.0);
    CHECK(std::fabs(volume_percent(volume_db(50)) - 50) < 0.11);
    CHECK_EQ(volume_db(0), -100.0f);
    CHECK_EQ(volume_db(150), 0.0f);
    CHECK_EQ(playback_order_name("Repeat (playlist)", 1), std::string("repeat-playlist"));
    CHECK_EQ(playback_order_name("Repeat (track)", 2), std::string("repeat-track"));
    CHECK_EQ(playback_order_name("Shuffle (albums)", 5), std::string("shuffle-albums"));
    CHECK_EQ(playback_order_name("Shuffle (directories)", 6), std::string("shuffle-folders"));
    CHECK_EQ(playback_order_name("", 4), std::string("shuffle-tracks"));
    CHECK_EQ(playback_order_name("Zufall", 99), std::string("default"));
}

TEST("web bridge: resampling keeps the duration, waveform points normalise to the loudest value") {
    std::vector<float> in(48000, 0.5f);
    CHECK_EQ(resample(in, 48000, 16000).size(), (size_t)16000);
    CHECK_EQ(resample(in, 22050, 44100).size(), (size_t)96000);
    CHECK_EQ(resample(in, 0, 44100).size(), in.size());
    double maxAmp = 0;
    const Json pts = waveform_points({ 0.25f, -0.5f, 0.0f }, true, false, maxAmp);
    CHECK_EQ(maxAmp, 0.5);
    CHECK_EQ(pts.items()[0].as_number(), 0.5);
    CHECK_EQ(pts.items()[1].as_number(), -1.0);
    const Json db = waveform_points({ 1.0f, 0.001f }, false, true, maxAmp);
    CHECK_EQ(db.items()[0].as_number(), 1.0);
    CHECK_EQ(db.items()[1].as_number(), 0.0);
}

TEST("web bridge: the injected script names the platform and defines fb2k, its transport goes first") {
    const std::string js = bridge_script("macos", "const T = {};\n");
    CHECK(js.find("const T = {};") < js.find("const host"));
    CHECK(js.find("platform: \"macos\"") != std::string::npos);
    CHECK(js.find("Object.defineProperty(window, 'fb2k'") != std::string::npos);
    CHECK(js.find("__fb2kEmit") != std::string::npos);
    CHECK(js.find("'platform-' + (host.platform === 'macos' ? 'mac' : host.platform)") != std::string::npos);
    CHECK(js.find("window, 'gf'") == std::string::npos);
    const std::string gf = bridge_script("macos", "const T = {};\n", Json::object().set("host", "JS Panel").set("version", "2.5.2"));
    CHECK(gf.find("Object.defineProperty(window, 'gf'") != std::string::npos);
    CHECK(gf.find("Object.defineProperty(window, 'fb2k'") == std::string::npos);
    CHECK(gf.find("{\"host\":\"JS Panel\",\"version\":\"2.5.2\"}") != std::string::npos);
    CHECK(gf.find("'gf/' + method") != std::string::npos);
    CHECK(gf.find("app-region") != std::string::npos);
    CHECK(gf.find("'__window.drag'") != std::string::npos);
    CHECK(js.find("'__window.drag'") == std::string::npos);
    CHECK(js.find("if (e.metaKey && !e.ctrlKey) Object.defineProperty(e, 'ctrlKey'") != std::string::npos);
    CHECK(js.find("options.box !== 'device-pixel-content-box'") != std::string::npos);
    CHECK(gf.find("box: 'content-box'") != std::string::npos);
}

TEST("web bridge: WebView2 gets the shared buffer events through its own chrome.webview, CSS drag and a late root") {
    const std::string js = bridge_script("windows", "const T = {};\n");
    CHECK(js.find("wv.addEventListener = (t, f, o) => t === 'sharedbufferreceived'") != std::string::npos);
    CHECK(js.find("if (document.documentElement) mark();") != std::string::npos);
    CHECK(js.find("observe(document, { childList: true })") != std::string::npos);
    const std::string gf = bridge_script("windows", "const T = {};\n", Json::object().set("host", "JS Panel"));
    const auto drag = gf.find("'__window.drag'"), macOnly = gf.find("if (host.platform === 'macos')");
    CHECK(drag != std::string::npos);
    CHECK(macOnly != std::string::npos);
    CHECK(drag < macOnly);
    CHECK(gf.find("'__window.chrome'") > macOnly);
}

TEST("web bridge: the MCP's evaluate wraps an expression or statements and answers through __mcp.result") {
    const std::string e = eval_script(7, "document.title", true);
    CHECK(e.find("(async () => (document.title\n))()") != std::string::npos);
    CHECK(e.find("'__mcp.result', Object.assign({ id: 7 }") != std::string::npos);
    CHECK(e.find("send({ error:") != std::string::npos);
    const std::string s = eval_script(8, "const a = 2; return a * 3;", false);
    CHECK(s.find("(async () => {\nconst a = 2; return a * 3;\n})()") != std::string::npos);
    CHECK(bridge_script("windows", "const T = {};\n").find("'__fb2kInvoke'") != std::string::npos);
}

TEST("web bridge: the page console keeps the last 500 lines and hands out only the new ones") {
    unsigned long long seen = 0;
    console_since(seen);
    console_push("main", "log", "one");
    console_push("popup-1", "error", "two");
    auto lines = console_since(seen);
    CHECK_EQ(lines.size(), (std::size_t)2);
    CHECK_EQ(lines[1].window, std::string("popup-1"));
    CHECK_EQ(lines[1].level, std::string("error"));
    CHECK(console_since(seen).empty());
    for (int i = 0; i < 600; ++i) console_push("main", "log", std::to_string(i));
    unsigned long long all = 0;
    lines = console_since(all);
    CHECK_EQ(lines.size(), (std::size_t)500);
    CHECK_EQ(lines.back().text, std::string("599"));
    CHECK_EQ(all, seen + 600);
}

TEST("web bridge: path variables expand case-insensitively, FNV-1a is stable") {
    CHECK_EQ(expand_path_vars("%Profile%/webview-ui", { { "%profile%", "/p" } }), std::string("/p/webview-ui"));
    CHECK_EQ(expand_path_vars("no vars", { { "%profile%", "/p" } }), std::string("no vars"));
    CHECK_EQ(fnv1a(""), 1469598103934665603ull);
    CHECK(fnv1a("a") != fnv1a("b"));
}

TEST("waveform: extremes keep the sign of each point's loudest sample") {
    std::vector<float> pcm = { 0.1f, -0.9f, 0.2f, 0.3f, 0.8f, -0.1f, 0.0f, 0.05f };
    jsp::WaveformBuilder b(2, 1);
    b.add(pcm.data(), pcm.size(), 1, 8);
    const jsp::Waveform w = b.finish();
    CHECK_EQ(w.extremes.size(), (size_t)2);
    CHECK(std::fabs(w.extremes[0] + 0.9f) < 1e-6f);
    CHECK(std::fabs(w.extremes[1] - 0.8f) < 1e-6f);
}

TEST("web bridge: the origin move reads every saved value once and restores only the missing ones, top frame of the new origin only") {
    const std::string page = migrate_page("send(s);");
    CHECK(page.find("localStorage.key(i)") != std::string::npos);
    CHECK(page.find("const s = JSON.stringify(d); send(s);") != std::string::npos);
    const std::string js = restore_script(Json::object().set("a", "1").set("q\"x", "</script>"), "https://foo-ui-webview2.local");
    CHECK(js.rfind("if (window === window.top && location.origin === \"https://foo-ui-webview2.local\")", 0) == 0);
    CHECK(js.find("if (localStorage.getItem(k) === null) localStorage.setItem(k, d[k])") != std::string::npos);
    CHECK(js.find("\"q\\\"x\":") != std::string::npos);
}

TEST("web bridge: player shortcuts are coded as foobar2000's key code with HOTKEYF modifiers") {
    CHECK_EQ(shortcut_code(0x50, true, false, false, false), 0x250u);
    CHECK_EQ(shortcut_code(0x20, false, false, false, false), 0x20u);
    CHECK_EQ(shortcut_code(0x1B5, false, true, true, true), 0xDB5u);
}

TEST("web bridge: an .ico's entry is the smallest one at least the asked size, else the largest") {
    std::string ico("\0\0\1\0\3\0", 6);
    auto entry = [&](int w, unsigned len, unsigned off) {
        std::string e(16, '\0');
        e[0] = (char)w;
        e[1] = (char)w;
        e[8] = (char)(len & 255);
        e[9] = (char)(len >> 8);
        e[12] = (char)(off & 255);
        e[13] = (char)(off >> 8);
        ico += e;
    };
    entry(16, 10, 54);
    entry(32, 10, 64);
    entry(0, 10, 74);
    ico += std::string(30, 'x');
    std::size_t off = 0, len = 0;
    CHECK(ico_pick(ico, 20, off, len));
    CHECK_EQ(off, (std::size_t)64);
    CHECK(ico_pick(ico, 16, off, len));
    CHECK_EQ(off, (std::size_t)54);
    CHECK(ico_pick(ico, 300, off, len));
    CHECK_EQ(off, (std::size_t)74);
    CHECK(!ico_pick(std::string_view(ico).substr(0, 60), 16, off, len));
    CHECK(!ico_pick("nope", 16, off, len));
}
