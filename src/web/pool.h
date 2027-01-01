#pragma once
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace jsp::web {

class Pool {
public:
    explicit Pool(unsigned workers);
    ~Pool();
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;

    void post(std::function<void()> job);
    std::size_t pending() const;
    unsigned size() const { return static_cast<unsigned>(m_workers.size()); }

    static unsigned clamp_workers(unsigned want, unsigned lo, unsigned hi);

private:
    void run();

    std::vector<std::thread> m_workers;
    std::deque<std::function<void()>> m_jobs;
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_stop = false;
};

}
