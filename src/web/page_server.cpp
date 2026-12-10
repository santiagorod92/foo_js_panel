#include "page_server.h"
#include "mcp/mcp.h"

#include <algorithm>
#include <chrono>
#include <future>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace jsp::web {

namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
void close_socket(Socket s) { closesocket(s); }
constexpr int kSendFlags = 0;
#else
using Socket = int;
constexpr Socket kNoSocket = -1;
void close_socket(Socket s) { ::close(s); }
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
#endif

constexpr int kIdleMs = 15000;
constexpr auto kHandlerWait = std::chrono::seconds(120);

void set_timeout(Socket s, int ms) {
#ifdef _WIN32
    DWORD t = (DWORD)ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&t, sizeof t);
#else
    timeval t{ ms / 1000, (ms % 1000) * 1000 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
#endif
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

const char* reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 504: return "Gateway Timeout";
    default: return status < 400 ? "OK" : "Error";
    }
}

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

bool same_secret(const std::string& a, const std::string& b) {
    unsigned diff = (unsigned)(a.size() ^ b.size());
    for (std::size_t i = 0; i < a.size(); ++i) diff |= (unsigned char)a[i] ^ (unsigned char)(i < b.size() ? b[i] : 0);
    return diff == 0;
}

bool send_all(Socket s, const std::string& data) {
    for (std::size_t sent = 0; sent < data.size();) {
        const int n = (int)send(s, data.data() + sent, (int)std::min<std::size_t>(data.size() - sent, 1 << 20), kSendFlags);
        if (n <= 0) return false;
        sent += (std::size_t)n;
    }
    return true;
}

Response plain(int status) {
    Response r;
    r.status = status;
    r.mime = "text/plain";
    r.body = std::string(reason(status)) + "\n";
    r.cache = "no-store";
    return r;
}

}

struct PageServer::State {
    std::atomic<bool> stop{ false };
    std::string token;
    Handler handler;
};

namespace {

Response answer(const std::shared_ptr<PageServer::State>& state, const PageRequest& req) {
    auto promise = std::make_shared<std::promise<Response>>();
    auto settled = std::make_shared<std::atomic<bool>>(false);
    std::future<Response> result = promise->get_future();
    state->handler(req, [promise, settled](Response r) {
        if (!settled->exchange(true)) promise->set_value(std::move(r));
    });
    if (result.wait_for(kHandlerWait) != std::future_status::ready) return plain(504);
    return result.get();
}

void connection(std::shared_ptr<PageServer::State> state, Socket client) {
    set_timeout(client, kIdleMs);
    std::string data;
    char buf[16384];
    while (!state->stop) {
        pui::mcp::HttpRequest raw;
        pui::mcp::Parse parsed = pui::mcp::parse_http_request(data, raw, 1u << 20);
        while (parsed == pui::mcp::Parse::Incomplete && !state->stop) {
            const int n = (int)recv(client, buf, sizeof buf, 0);
            if (n <= 0) return close_socket(client);
            data.append(buf, (std::size_t)n);
            parsed = pui::mcp::parse_http_request(data, raw, 1u << 20);
        }
        if (parsed != pui::mcp::Parse::Done) {
            if (parsed != pui::mcp::Parse::Incomplete) send_all(client, format_page_response(plain(parsed == pui::mcp::Parse::TooLarge ? 413 : 400), false));
            break;
        }
        data.erase(0, data.find("\r\n\r\n") + 4 + raw.body.size());
        PageRequest req{ raw.method, raw.target, raw.headers };
        const bool head = req.method == "HEAD";
        Response r;
        if (req.method != "GET" && !head) r = plain(405);
        else if (!cookie_has(req.headers["cookie"], kPageCookie, state->token)) r = plain(403);
        else r = answer(state, req);
        if (!send_all(client, format_page_response(r, head))) break;
        std::string conn = req.headers["connection"];
        std::transform(conn.begin(), conn.end(), conn.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (conn == "close" || r.status == 403) break;
    }
    close_socket(client);
}

}

bool cookie_has(const std::string& header, const std::string& name, const std::string& value) {
    if (value.empty()) return false;
    std::size_t start = 0;
    while (start <= header.size()) {
        const std::size_t end = std::min(header.find(';', start), header.size());
        const std::string pair = header.substr(start, end - start);
        const std::size_t eq = pair.find('=');
        if (eq != std::string::npos && trim(pair.substr(0, eq)) == name && same_secret(trim(pair.substr(eq + 1)), value)) return true;
        start = end + 1;
    }
    return false;
}

std::string format_page_response(const Response& r, bool headOnly) {
    std::string out = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\n";
    out += "Content-Type: " + r.mime + "\r\n";
    out += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    out += "Cache-Control: " + r.cache + "\r\n";
    if (!r.etag.empty()) out += "ETag: " + r.etag + "\r\n";
    out += "X-Content-Type-Options: nosniff\r\nConnection: keep-alive\r\n\r\n";
    if (!headOnly) out += r.body;
    return out;
}

PageServer::~PageServer() { stop(); }

bool PageServer::start(int firstPort, int tries, std::string token, Handler handler, std::string& error) {
    stop();
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        error = "WSAStartup failed";
        return false;
    }
#endif
    Socket s = kNoSocket;
    for (int n = 0; n < std::max(tries, 1) && s == kNoSocket; ++n) {
        s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == kNoSocket) break;
        int one = 1;
#ifdef _WIN32
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&one, sizeof one);
#else
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons((unsigned short)(firstPort ? firstPort + n : 0));
        if (bind(s, (const sockaddr*)&addr, sizeof addr) != 0 || listen(s, 16) != 0) {
            close_socket(s);
            s = kNoSocket;
        }
    }
    if (s == kNoSocket) {
        error = "no free port from " + std::to_string(firstPort) + " to " + std::to_string(firstPort + std::max(tries, 1) - 1);
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    sockaddr_in bound{};
    socklen_t len = sizeof bound;
    getsockname(s, (sockaddr*)&bound, &len);
    m_port = ntohs(bound.sin_port);
    m_token = std::move(token);
    m_state = std::make_shared<State>();
    m_state->token = m_token;
    m_state->handler = std::move(handler);
    m_thread = std::thread([state = m_state, s] {
        while (!state->stop) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(s, &set);
            timeval tv{ 0, 200 * 1000 };
            if (select((int)s + 1, &set, nullptr, nullptr, &tv) <= 0) continue;
            const Socket client = accept(s, nullptr, nullptr);
            if (client == kNoSocket) continue;
            std::thread(connection, state, client).detach();
        }
        close_socket(s);
    });
    return true;
}

void PageServer::stop() {
    if (!m_thread.joinable()) return;
    m_state->stop = true;
    m_thread.join();
    m_state.reset();
    m_port = 0;
#ifdef _WIN32
    WSACleanup();
#endif
}

}
