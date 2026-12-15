// Tests for the ThreadPool.

#include <atomic>
#include <chrono>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include "test_util.hpp"
#include "thread_pool.hpp"

using namespace std::chrono_literals;

TEST(runs_every_task_exactly_once) {
    std::atomic<int> counter{0};
    {
        ThreadPool pool(4, 10000);
        for (int i = 0; i < 1000; ++i) {
            CHECK(pool.enqueue([&counter] { ++counter; }));
        }
    }  // destructor runs the remaining tasks
    CHECK_EQ(counter.load(), 1000);
}

TEST(uses_multiple_worker_threads_concurrently) {
    // All tasks wait for each other, so this only passes if they run at the same time.
    constexpr int kThreads = 4;
    std::atomic<int> arrived{0};
    std::atomic<bool> all_arrived{false};
    std::mutex m;
    std::set<std::thread::id> ids;

    {
        ThreadPool pool(kThreads, 16);
        for (int i = 0; i < kThreads; ++i) {
            pool.enqueue([&] {
                {
                    std::lock_guard<std::mutex> lock(m);
                    ids.insert(std::this_thread::get_id());
                }
                if (++arrived == kThreads) all_arrived = true;
                auto deadline = std::chrono::steady_clock::now() + 5s;
                while (!all_arrived && std::chrono::steady_clock::now() < deadline) {
                    std::this_thread::sleep_for(1ms);
                }
            });
        }
    }
    CHECK(all_arrived.load());
    CHECK_EQ(ids.size(), static_cast<std::size_t>(kThreads));
}

TEST(worker_count_is_bounded) {
    constexpr int kThreads = 3;
    std::mutex m;
    std::set<std::thread::id> ids;
    {
        ThreadPool pool(kThreads, 10000);
        for (int i = 0; i < 500; ++i) {
            pool.enqueue([&] {
                std::lock_guard<std::mutex> lock(m);
                ids.insert(std::this_thread::get_id());
            });
        }
    }
    CHECK(ids.size() <= static_cast<std::size_t>(kThreads));
    CHECK(!ids.empty());
}

TEST(full_queue_rejects_tasks_without_running_them) {
    std::atomic<bool> release{false};
    std::atomic<bool> started{false};
    std::atomic<int> ran{0};
    bool rejected = false;

    {
        ThreadPool pool(1, 2);  // 1 worker, queue holds 2

        // Keep the only worker busy.
        pool.enqueue([&] {
            started = true;
            while (!release) std::this_thread::sleep_for(1ms);
        });
        while (!started) std::this_thread::sleep_for(1ms);

        CHECK(pool.enqueue([&] { ++ran; }));
        CHECK(pool.enqueue([&] { ++ran; }));
        rejected = !pool.enqueue([&] { ++ran; });  // queue full

        release = true;
    }
    CHECK(rejected);
    CHECK_EQ(ran.load(), 2);  // the rejected task did not run
}

TEST(destructor_drains_queued_tasks) {
    std::atomic<int> done{0};
    {
        ThreadPool pool(1, 100);
        for (int i = 0; i < 20; ++i) {
            pool.enqueue([&] {
                std::this_thread::sleep_for(2ms);
                ++done;
            });
        }
    }
    CHECK_EQ(done.load(), 20);
}

TEST(throwing_task_does_not_kill_the_worker) {
    std::atomic<int> after{0};
    {
        ThreadPool pool(1, 100);  // one worker, so later tasks only run if it survives
        pool.enqueue([] { throw std::runtime_error("bad task"); });
        pool.enqueue([] { throw 7; });
        for (int i = 0; i < 10; ++i) pool.enqueue([&] { ++after; });
    }
    CHECK_EQ(after.load(), 10);
}

TEST(idle_pool_shuts_down_promptly) {
    auto start = std::chrono::steady_clock::now();
    { ThreadPool pool(8, 8); }
    auto elapsed = std::chrono::steady_clock::now() - start;
    CHECK(elapsed < 2s);  // idle workers must wake up
}

TEST(concurrent_producers) {
    std::atomic<int> counter{0};
    {
        ThreadPool pool(4, 100000);
        std::vector<std::thread> producers;
        for (int p = 0; p < 4; ++p) {
            producers.emplace_back([&] {
                for (int i = 0; i < 500; ++i) pool.enqueue([&counter] { ++counter; });
            });
        }
        for (auto& t : producers) t.join();
    }
    CHECK_EQ(counter.load(), 2000);
}

int main() { return testing_util::run_all_tests(); }
