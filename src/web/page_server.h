#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>

namespace jsp::web {

struct Response {
    int status = 200;
    std::string body, mime = "application/octet-stream", etag, cache = "no-cache";
};

struct PageRequest {
    std::string method, target;
    std::map<std::string, std::string> headers;
};

inline constexpr const char* kPageCookie = "jsp_page";

bool cookie_has(const std::string& header, const std::string& name, const std::string& value);
std::string format_page_response(const Response& r, bool headOnly);

class PageServer {
public:
    using Handler = std::function<void(const PageRequest&, std::function<void(Response)>)>;
    ~PageServer();
    bool start(int firstPort, int tries, std::string token, Handler handler, std::string& error);
    void stop();
    bool running() const { return m_thread.joinable(); }
    int port() const { return m_port; }
    std::string origin() const { return "http://127.0.0.1:" + std::to_string(m_port); }
    const std::string& token() const { return m_token; }

    struct State;

private:
    std::shared_ptr<State> m_state;
    std::thread m_thread;
    std::string m_token;
    int m_port = 0;
};

}
