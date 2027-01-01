#pragma once
#include <cstddef>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace jsp {

template <class T>
class ImageCache {
public:
    ImageCache(std::size_t maxBytes, std::size_t maxCount) : m_maxBytes(maxBytes), m_maxCount(maxCount) {}

    bool get(const std::string& key, T& out) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto it = m_index.find(key);
        if (it == m_index.end()) return false;
        m_order.splice(m_order.begin(), m_order, it->second);
        out = it->second->value;
        return true;
    }

    void put(const std::string& key, T value, std::size_t bytes) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto it = m_index.find(key);
        if (it != m_index.end()) {
            m_bytes -= it->second->bytes;
            it->second->value = std::move(value);
            it->second->bytes = bytes;
            m_bytes += bytes;
            m_order.splice(m_order.begin(), m_order, it->second);
        } else {
            m_order.push_front(Entry{ key, std::move(value), bytes });
            m_index.emplace(key, m_order.begin());
            m_bytes += bytes;
        }
        evict();
    }

    void clear() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_order.clear();
        m_index.clear();
        m_bytes = 0;
    }

    std::size_t count() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_order.size();
    }

    std::size_t bytes() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_bytes;
    }

private:
    struct Entry {
        std::string key;
        T value;
        std::size_t bytes;
    };

    void evict() {
        while (!m_order.empty() && (m_bytes > m_maxBytes || m_order.size() > m_maxCount)) {
            Entry& back = m_order.back();
            m_bytes -= back.bytes;
            m_index.erase(back.key);
            m_order.pop_back();
        }
    }

    mutable std::mutex m_mutex;
    std::list<Entry> m_order;
    std::unordered_map<std::string, typename std::list<Entry>::iterator> m_index;
    std::size_t m_bytes = 0;
    std::size_t m_maxBytes;
    std::size_t m_maxCount;
};

}
