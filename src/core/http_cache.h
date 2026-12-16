#pragma once
#include "js_engine.h"
#include <cstddef>
#include <list>
#include <map>
#include <mutex>
#include <string>

namespace jsp {

double http_freshness(const std::vector<std::pair<std::string, std::string>>& headers, double now);
long long http_date(const std::string& text);
bool http_cacheable_request(const HttpRequest& r);

class HttpCache {
public:
    explicit HttpCache(std::string dir, std::size_t memoryBytes = 32u << 20, std::size_t files = 1000, std::size_t maxEntry = 8u << 20);
    bool get(const HttpRequest& r, double now, HttpResponse& out);
    void put(const HttpRequest& r, const HttpResponse& response, double now);

private:
    struct Entry {
        double expires = 0;
        HttpResponse response;
    };
    static std::string key_of(const HttpRequest& r);
    std::string file_for(const std::string& key) const;
    void remember(const std::string& key, const Entry& e);
    void prune();
    std::string m_dir;
    std::size_t m_memoryBytes, m_files, m_maxEntry, m_used = 0;
    std::mutex m_lock;
    std::list<std::pair<std::string, Entry>> m_recent;
    std::map<std::string, std::list<std::pair<std::string, Entry>>::iterator> m_index;
};

}
