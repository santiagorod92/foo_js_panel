#include "test.h"
#include "core/editor_console.h"

using namespace jsp;

namespace {

std::string echo(const std::string& code) { return "=" + code; }

}

TEST("editor console: an expression is echoed with its value") {
    EditorConsole c;
    const ConsoleReply r = c.submit("  1 + 1  ", echo);
    CHECK_EQ(r.echo, std::string("> 1 + 1\n"));
    CHECK_EQ(r.text, std::string("=1 + 1\n"));
    CHECK(!r.clear);
    CHECK(c.submit("   ", echo).text.empty());
}

TEST("editor console: :watch, :unwatch and :clear") {
    EditorConsole c;
    CHECK(c.watches(echo).find(":watch") != std::string::npos);
    CHECK_EQ(c.submit(":watch fb.Volume", echo).text, std::string("watch #1: fb.Volume\n"));
    c.submit(":watch a\nb", echo);
    CHECK(c.watching());
    CHECK_EQ(c.watches(echo), std::string("#1  fb.Volume = =fb.Volume\n#2  a\nb = =a b"));
    CHECK_EQ(c.submit(":unwatch 3", echo).text, std::string("no watch #3\n"));
    CHECK_EQ(c.submit(":unwatch 1", echo).text, std::string("watch #1 removed\n"));
    CHECK_EQ(c.watches(echo), std::string("#1  a\nb = =a b"));
    c.submit(":unwatch", echo);
    CHECK(!c.watching());
    CHECK(c.submit(":clear", echo).clear);
    CHECK_EQ(c.submit(":watch", echo).text, std::string("usage: :watch EXPRESSION\n"));
    CHECK_EQ(c.submit(":watchx", echo).text, std::string("=:watchx\n"));
}

TEST("editor completion: the identifier chain before the caret is the object, the word being typed the prefix") {
    CompletionQuery q = completion_query("    const h = fb.GetNow");
    CHECK(q.valid);
    CHECK_EQ(q.path, std::string("fb"));
    CHECK_EQ(q.prefix, std::string("GetNow"));
    q = completion_query("x(window.Panel.");
    CHECK(q.valid && q.path == "window.Panel" && q.prefix.empty());
    q = completion_query("let a = on_pa");
    CHECK(q.valid && q.path.empty() && q.prefix == "on_pa");
    CHECK(!completion_query("foo().ba").valid);
    CHECK(!completion_query("list[0].Na").valid);
    CHECK(!completion_query("a..b").valid);
    CHECK(!completion_query("1.5").valid);
}

TEST("editor completion: names starting with the prefix come first, then case-insensitive ones, capped") {
    const std::vector<std::string> names = { "GetNowPlaying", "getnowhere", "GetFocusItem", "Get", "GetNowPlayingV2" };
    CHECK(filter_completions(names, "GetNow") == (std::vector<std::string>{ "GetNowPlaying", "GetNowPlayingV2", "getnowhere" }));
    CHECK(filter_completions(names, "Get", 2) == (std::vector<std::string>{ "GetNowPlaying", "GetFocusItem" }));
    CHECK_EQ(filter_completions(names, "").size(), names.size());
}
