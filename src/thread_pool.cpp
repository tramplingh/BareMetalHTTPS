#include "thread_pool.hpp"

#include <utility>

ThreadPool::ThreadPool(std::size_t num_threads, std::size_t max_queue_size)
    : stop(false), max_queue(max_queue_size) {
    workers.reserve(num_threads);
    for (std::size_t i = 0; i < num_threads; ++i) {
        workers.emplace_back([this] { worker_loop(); });
    }
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard<std::mutex> lock(queue_mutex);
        stop = true;
    }
    condition.notify_all();
    for (std::thread& w : workers) {
        if (w.joinable()) w.join();
    }
}

bool ThreadPool::enqueue(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lock(queue_mutex);
        if (stop || tasks.size() >= max_queue) return false;
        tasks.push(std::move(task));
    }
    condition.notify_one();
    return true;
}

void ThreadPool::worker_loop() {
    while (true) {
        std::function<void()> task;

        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            condition.wait(lock, [this] { return stop || !tasks.empty(); });

            // On shutdown, finish the queued tasks before exiting.
            if (stop && tasks.empty()) return;

            task = std::move(tasks.front());
            tasks.pop();
        }

        // Run outside the lock. A failing task must not kill the worker.
        try {
            task();
        } catch (...) {
        }
    }
}
