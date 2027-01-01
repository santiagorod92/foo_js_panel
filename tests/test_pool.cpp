#include "test.h"
#include "web/pool.h"

#include <condition_variable>
#include <mutex>

using jsp::web::Pool;

TEST("pool clamps the worker count") {
    CHECK_EQ(Pool::clamp_workers(0, 2, 6), 2u);
    CHECK_EQ(Pool::clamp_workers(1, 2, 6), 2u);
    CHECK_EQ(Pool::clamp_workers(4, 2, 6), 4u);
    CHECK_EQ(Pool::clamp_workers(16, 2, 6), 6u);
    CHECK_EQ(Pool(0).size(), 1u);
}

TEST("pool runs every posted job") {
    Pool pool(3);
    std::mutex m;
    std::condition_variable cv;
    int done = 0;
    const int total = 200;
    for (int i = 0; i < total; ++i)
        pool.post([&] {
            std::lock_guard<std::mutex> lock(m);
            if (++done == total) cv.notify_all();
        });
    std::unique_lock<std::mutex> lock(m);
    cv.wait(lock, [&] { return done == total; });
    CHECK_EQ(done, total);
}

TEST("pool never runs more jobs at once than it has workers") {
    const int workers = 4;
    Pool pool(workers);
    std::mutex m;
    std::condition_variable cv;
    int active = 0, peak = 0, finished = 0;
    bool release = false;
    const int total = 20;
    for (int i = 0; i < total; ++i)
        pool.post([&] {
            {
                std::unique_lock<std::mutex> lock(m);
                ++active;
                if (active > peak) peak = active;
                cv.notify_all();
                cv.wait(lock, [&] { return release; });
                --active;
                ++finished;
            }
            cv.notify_all();
        });
    {
        std::unique_lock<std::mutex> lock(m);
        cv.wait(lock, [&] { return active == workers; });
        CHECK_EQ(active, workers);
        release = true;
    }
    cv.notify_all();
    std::unique_lock<std::mutex> lock(m);
    cv.wait(lock, [&] { return finished == total; });
    CHECK_EQ(peak, workers);
    CHECK_EQ(finished, total);
}
