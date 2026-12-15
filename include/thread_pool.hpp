#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

// Fixed worker threads pulling tasks from a bounded queue.
class ThreadPool {
public:
    ThreadPool(std::size_t num_threads, std::size_t max_queue = 1024);

    // Runs the tasks still queued, then joins the workers.
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Returns false (task not run) if the queue is full or the pool is stopping.
    bool enqueue(std::function<void()> task);

private:
    void worker_loop();

    std::vector<std::thread> workers;
    std::queue<std::function<void()>> tasks;
    std::mutex queue_mutex;              // protects tasks and stop
    std::condition_variable condition;
    bool stop;
    std::size_t max_queue;
};
