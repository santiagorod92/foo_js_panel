#include "web/pool.h"

#include <algorithm>
#include <utility>

namespace jsp::web {

Pool::Pool(unsigned workers) {
    workers = std::max(1u, workers);
    m_workers.reserve(workers);
    for (unsigned i = 0; i < workers; ++i) m_workers.emplace_back([this] { run(); });
}

Pool::~Pool() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
        m_jobs.clear();
    }
    m_cv.notify_all();
    for (auto& w : m_workers)
        if (w.joinable()) w.join();
}

void Pool::post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stop) return;
        m_jobs.push_back(std::move(job));
    }
    m_cv.notify_one();
}

std::size_t Pool::pending() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_jobs.size();
}

unsigned Pool::clamp_workers(unsigned want, unsigned lo, unsigned hi) {
    if (want == 0) want = lo;
    return std::min(std::max(want, lo), hi);
}

void Pool::run() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_jobs.empty()) return;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        job();
    }
}

}
