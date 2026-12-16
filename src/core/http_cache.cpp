#include "http_cache.h"
#include "fs_util.h"
#include "js_api_util.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>

namespace jsp {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

const std::string* header(const std::vector<std::pair<std::string, std::string>>& headers, const char* name) {
    for (const auto& [k, v] : headers)
        if (lower(k) == name) return &v;
    return nullptr;
}

long long days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

}

long long http_date(const std::string& text) {
    static const char* months[] = { "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec" };
    char mon[4] = {};
    int day = 0, year = 0, h = 0, m = 0, s = 0;
    const auto comma = text.find(',');
    const std::string rest = comma == std::string::npos ? text : text.substr(comma + 1);
    if (std::sscanf(rest.c_str(), " %d %3s %d %d:%d:%d", &day, mon, &year, &h, &m, &s) != 6) return -1;
    const std::string month = lower(mon);
    for (unsigned i = 0; i < 12; ++i)
        if (month == months[i]) return days_from_civil(year, i + 1, (unsigned)day) * 86400 + h * 3600 + m * 60 + s;
    return -1;
}

double http_freshness(const std::vector<std::pair<std::string, std::string>>& headers, double now) {
    double age = 0;
    if (const std::string* a = header(headers, "age")) age = std::max(0.0, std::atof(a->c_str()));
    if (const std::string* vary = header(headers, "vary"))
        if (trim(*vary) == "*") return 0;
    if (const std::string* cc = header(headers, "cache-control")) {
        const std::string v = lower(*cc);
        if (v.find("no-store") != std::string::npos || v.find("no-cache") != std::string::npos) return 0;
        const auto at = v.find("max-age=");
        if (at != std::string::npos && (at == 0 || v[at - 1] == ' ' || v[at - 1] == ',')) return std::max(0.0, std::atof(v.c_str() + at + 8) - age);
    }
    if (const std::string* ex = header(headers, "expires")) {
        const long long expires = http_date(*ex);
        if (expires < 0) return 0;
        const std::string* d = header(headers, "date");
        const long long date = d ? http_date(*d) : -1;
        return std::max(0.0, (double)expires - (date >= 0 ? (double)date : now) - age);
    }
    return 0;
}

bool http_cacheable_request(const HttpRequest& r) {
    if (r.method != "GET" || !r.body.empty()) return false;
    for (const auto& h : r.headers) {
        const std::string name = lower(trim(h.substr(0, h.find(':'))));
        if (name == "authorization" || name == "cookie" || name == "cache-control" || name == "pragma" || name.rfind("if-", 0) == 0) return false;
    }
    return true;
}

HttpCache::HttpCache(std::string dir, std::size_t memoryBytes, std::size_t files, std::size_t maxEntry)
    : m_dir(std::move(dir)), m_memoryBytes(memoryBytes), m_files(files), m_maxEntry(maxEntry) {}

std::string HttpCache::key_of(const HttpRequest& r) {
    std::vector<std::string> headers;
    for (const auto& h : r.headers) headers.push_back(lower(trim(h.substr(0, h.find(':')))) + ":" + trim(h.find(':') == std::string::npos ? "" : h.substr(h.find(':') + 1)));
    std::sort(headers.begin(), headers.end());
    std::string key = r.url;
    for (const auto& h : headers) key += "\t" + h;
    return key;
}

std::string HttpCache::file_for(const std::string& key) const {
    char name[32];
    std::snprintf(name, sizeof name, "%016llx.http", fnv1a(key));
    return m_dir.empty() ? std::string() : fs_utf8(fs_path(m_dir) / name);
}

void HttpCache::remember(const std::string& key, const Entry& e) {
    auto it = m_index.find(key);
    if (it != m_index.end()) {
        m_used -= it->second->second.response.text.size();
        m_recent.erase(it->second);
    }
    m_recent.emplace_front(key, e);
    m_index[key] = m_recent.begin();
    m_used += e.response.text.size();
    while (m_used > m_memoryBytes && !m_recent.empty()) {
        m_used -= m_recent.back().second.response.text.size();
        m_index.erase(m_recent.back().first);
        m_recent.pop_back();
    }
}

bool HttpCache::get(const HttpRequest& r, double now, HttpResponse& out) {
    if (!http_cacheable_request(r)) return false;
    const std::string key = key_of(r);
    std::lock_guard<std::mutex> lock(m_lock);
    auto it = m_index.find(key);
    if (it != m_index.end()) {
        if (it->second->second.expires <= now) return false;
        m_recent.splice(m_recent.begin(), m_recent, it->second);
        out = it->second->second.response;
        return true;
    }
    const std::string file = file_for(key);
    if (file.empty()) return false;
    const std::string bytes = read_file(file);
    std::size_t at = bytes.find('\n');
    if (at == std::string::npos || bytes.compare(0, at, key) != 0) return false;
    Entry e;
    char* end = nullptr;
    e.expires = std::strtod(bytes.c_str() + at + 1, &end);
    if (!end || *end != '\n' || e.expires <= now) return false;
    at = (std::size_t)(end - bytes.c_str()) + 1;
    e.response.status = std::atoi(bytes.c_str() + at);
    at = bytes.find('\n', at);
    while (at != std::string::npos && at + 1 < bytes.size() && bytes[at + 1] != '\n') {
        const std::size_t next = bytes.find('\n', at + 1);
        if (next == std::string::npos) return false;
        const std::string line = bytes.substr(at + 1, next - at - 1);
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) return false;
        e.response.headers.emplace_back(line.substr(0, tab), line.substr(tab + 1));
        at = next;
    }
    if (at == std::string::npos || at + 1 >= bytes.size()) return false;
    e.response.text = bytes.substr(at + 2);
    remember(key, e);
    out = e.response;
    return true;
}

void HttpCache::put(const HttpRequest& r, const HttpResponse& response, double now) {
    if (!http_cacheable_request(r) || response.status != 200 || !response.error.empty() || response.text.size() > m_maxEntry) return;
    if (header(response.headers, "set-cookie")) return;
    const double fresh = http_freshness(response.headers, now);
    if (fresh <= 0) return;
    Entry e{ now + fresh, response };
    const std::string key = key_of(r);
    std::lock_guard<std::mutex> lock(m_lock);
    remember(key, e);
    const std::string file = file_for(key);
    if (file.empty() || key.find('\n') != std::string::npos) return;
    char head[64];
    std::snprintf(head, sizeof head, "%.0f\n%d\n", e.expires, response.status);
    std::string bytes = key + "\n" + head;
    for (const auto& [k, v] : response.headers)
        if (k.find_first_of("\t\n") == std::string::npos && v.find('\n') == std::string::npos) bytes += k + "\t" + v + "\n";
    bytes += "\n" + response.text;
    std::error_code ec;
    std::filesystem::create_directories(fs_path(m_dir), ec);
    const std::string temp = file + ".tmp";
    if (!write_file(temp, bytes)) return;
    std::filesystem::rename(fs_path(temp), fs_path(file), ec);
    if (ec) std::filesystem::remove(fs_path(temp), ec);
    prune();
}

void HttpCache::prune() {
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(fs_path(m_dir), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (it->path().extension() != ".http") continue;
        std::error_code e2;
        found.emplace_back(it->last_write_time(e2), it->path());
    }
    if (found.size() <= m_files) return;
    std::sort(found.begin(), found.end());
    for (std::size_t i = 0; i < found.size() - m_files; ++i) std::filesystem::remove(found[i].second, ec);
}

}
