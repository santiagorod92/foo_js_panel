#include "test.h"
#include "web/page_server.h"

#include <atomic>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

using namespace jsp::web;

namespace {

#ifdef _WIN32
using Sock = SOCKET;
void close_sock(Sock s) { closesocket(s); }
#else
using Sock = int;
void close_sock(Sock s) { ::close(s); }
#endif

Sock dial(int port) {
    Sock s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((unsigned short)port);
#ifdef _WIN32
    DWORD t = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof t);
#else
    timeval t{ 5, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
#endif
    connect(s, (const sockaddr*)&addr, sizeof addr);
    return s;
}

std::string exchange(Sock s, const std::string& request, const std::string& until) {
    send(s, request.data(), (int)request.size(), 0);
    std::string out;
    char buf[4096];
    while (out.find(until) == std::string::npos) {
        const int n = (int)recv(s, buf, sizeof buf, 0);
        if (n <= 0) break;
        out.append(buf, (std::size_t)n);
    }
    return out;
}

}

TEST("page server: the cookie must carry the token under its own name") {
    CHECK(cookie_has("jsp_page=abc", "jsp_page", "abc"));
    CHECK(cookie_has("a=1; jsp_page=abc; b=2", "jsp_page", "abc"));
    CHECK(cookie_has("a=1;jsp_page = abc", "jsp_page", "abc"));
    CHECK(!cookie_has("jsp_page=abcd", "jsp_page", "abc"));
    CHECK(!cookie_has("xjsp_page=abc", "jsp_page", "abc"));
    CHECK(!cookie_has("", "jsp_page", "abc"));
    CHECK(!cookie_has("jsp_page=", "jsp_page", ""));
}

TEST("page server: a response carries its type, length, cache and etag, and HEAD drops the body") {
    Response r;
    r.body = "hello";
    r.mime = "text/plain";
    r.etag = "\"1\"";
    const std::string full = format_page_response(r, false);
    CHECK(full.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
    CHECK(full.find("Content-Length: 5\r\n") != std::string::npos);
    CHECK(full.find("Cache-Control: no-cache\r\n") != std::string::npos);
    CHECK(full.find("ETag: \"1\"\r\n") != std::string::npos);
    CHECK(full.size() > 5 && full.substr(full.size() - 5) == "hello");
    const std::string head = format_page_response(r, true);
    CHECK(head.substr(head.size() - 4) == "\r\n\r\n");
}

TEST("page server: refuses requests without the cookie and serves several on one connection with it") {
    PageServer server;
    std::atomic<int> calls{ 0 };
    std::string error;
    const bool started = server.start(0, 1, "secret", [&](const PageRequest& req, std::function<void(Response)> done) {
        ++calls;
        Response r;
        r.mime = "text/plain";
        r.body = "path=" + req.target;
        done(r);
    }, error);
    CHECK(started);
    if (!started) return;
    CHECK(server.port() > 0);
    CHECK_EQ(server.origin(), "http://127.0.0.1:" + std::to_string(server.port()));

    Sock anon = dial(server.port());
    const std::string refused = exchange(anon, "GET /index.html HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n", "\n\n");
    close_sock(anon);
    CHECK(refused.rfind("HTTP/1.1 403", 0) == 0);
    CHECK_EQ(calls.load(), 0);

    Sock s = dial(server.port());
    const std::string first = exchange(s, "GET /a.js?x=1 HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: jsp_page=secret\r\n\r\n", "path=/a.js?x=1");
    CHECK(first.rfind("HTTP/1.1 200", 0) == 0);
    CHECK(first.find("path=/a.js?x=1") != std::string::npos);
    const std::string second = exchange(s, "GET /b.css HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: jsp_page=secret\r\n\r\n", "path=/b.css");
    CHECK(second.find("path=/b.css") != std::string::npos);
    const std::string post = exchange(s, "POST /c HTTP/1.1\r\nCookie: jsp_page=secret\r\nContent-Length: 0\r\n\r\n", "\n\n");
    CHECK(post.rfind("HTTP/1.1 405", 0) == 0);
    close_sock(s);
    CHECK_EQ(calls.load(), 2);
    server.stop();
    CHECK(!server.running());
}
