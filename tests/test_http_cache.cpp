#include "test.h"
#include "core/http_cache.h"

#include <filesystem>

using namespace jsp;

namespace {

HttpRequest get(const std::string& url, std::vector<std::string> headers = {}) {
    HttpRequest r;
    r.method = "GET";
    r.url = url;
    r.headers = std::move(headers);
    return r;
}

HttpResponse reply(const std::string& body, std::vector<std::pair<std::string, std::string>> headers) {
    HttpResponse r;
    r.status = 200;
    r.text = body;
    r.headers = std::move(headers);
    return r;
}

std::string fresh_dir(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return dir.string();
}

}

TEST("http cache: dates and freshness follow Cache-Control, Expires and Age") {
    CHECK_EQ(http_date("Sun, 06 Nov 1994 08:49:37 GMT"), 784111777LL);
    CHECK_EQ(http_date("nonsense"), -1LL);
    CHECK_EQ(http_freshness({ { "cache-control", "public, max-age=600" } }, 0), 600.0);
    CHECK_EQ(http_freshness({ { "cache-control", "max-age=600" }, { "age", "100" } }, 0), 500.0);
    CHECK_EQ(http_freshness({ { "cache-control", "no-cache, max-age=600" } }, 0), 0.0);
    CHECK_EQ(http_freshness({ { "cache-control", "no-store" } }, 0), 0.0);
    CHECK_EQ(http_freshness({ { "cache-control", "s-maxage=600" } }, 0), 0.0);
    CHECK_EQ(http_freshness({ { "date", "Sun, 06 Nov 1994 08:49:37 GMT" }, { "expires", "Sun, 06 Nov 1994 09:49:37 GMT" } }, 0), 3600.0);
    CHECK_EQ(http_freshness({ { "expires", "0" } }, 0), 0.0);
    CHECK_EQ(http_freshness({ { "cache-control", "max-age=60" }, { "vary", "*" } }, 0), 0.0);
    CHECK_EQ(http_freshness({}, 0), 0.0);
}

TEST("http cache: only plain GETs without credentials or conditions are cached") {
    CHECK(http_cacheable_request(get("https://a/x", { "User-Agent: x" })));
    CHECK(!http_cacheable_request(get("https://a/x", { "Authorization: Bearer t" })));
    CHECK(!http_cacheable_request(get("https://a/x", { "If-None-Match: \"1\"" })));
    CHECK(!http_cacheable_request(get("https://a/x", { "Cache-Control: no-cache" })));
    HttpRequest post = get("https://a/x");
    post.method = "POST";
    CHECK(!http_cacheable_request(post));
}

TEST("http cache: a fresh reply is served until it expires, from memory and from the folder") {
    const std::string dir = fresh_dir("jsp-http-cache-test");
    {
        HttpCache c(dir);
        c.put(get("https://a/lyrics?q=1", { "Accept: application/json" }), reply("{\"ok\":1}\n\nend", { { "cache-control", "max-age=100" }, { "content-type", "application/json" } }), 1000);
        c.put(get("https://a/nocache"), reply("x", {}), 1000);
        HttpResponse out;
        CHECK(c.get(get("https://a/lyrics?q=1", { "accept:application/json" }), 1050, out));
        CHECK_EQ(out.text, std::string("{\"ok\":1}\n\nend"));
        CHECK(!c.get(get("https://a/lyrics?q=1"), 1050, out));
        CHECK(!c.get(get("https://a/lyrics?q=1", { "Accept: application/json" }), 1101, out));
        CHECK(!c.get(get("https://a/nocache"), 1001, out));
    }
    HttpCache again(dir);
    HttpResponse out;
    CHECK(again.get(get("https://a/lyrics?q=1", { "Accept: application/json" }), 1050, out));
    CHECK_EQ(out.status, 200);
    CHECK_EQ(out.text, std::string("{\"ok\":1}\n\nend"));
    CHECK_EQ(out.headers.size(), (size_t)2);
    CHECK(!again.get(get("https://a/lyrics?q=1", { "Accept: application/json" }), 1200, out));
    std::filesystem::remove_all(dir);
}

TEST("http cache: errors, cookies and oversized bodies are never stored") {
    HttpCache c("", 1 << 20, 0, 4);
    HttpResponse bad = reply("x", { { "cache-control", "max-age=100" } });
    bad.status = 404;
    c.put(get("https://a/1"), bad, 0);
    c.put(get("https://a/2"), reply("x", { { "cache-control", "max-age=100" }, { "set-cookie", "a=b" } }), 0);
    c.put(get("https://a/3"), reply("12345", { { "cache-control", "max-age=100" } }), 0);
    c.put(get("https://a/4"), reply("1234", { { "cache-control", "max-age=100" } }), 0);
    HttpResponse out;
    CHECK(!c.get(get("https://a/1"), 1, out));
    CHECK(!c.get(get("https://a/2"), 1, out));
    CHECK(!c.get(get("https://a/3"), 1, out));
    CHECK(c.get(get("https://a/4"), 1, out));
}
