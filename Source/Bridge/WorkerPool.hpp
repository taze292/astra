#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

namespace Astra
{
class WorkerPool
{
public:
    WorkerPool();

    bool Submit(std::size_t Size, std::function<void()> Run);

private:
    struct Job
    {
        std::size_t Size = 0;
        std::function<void()> Run;
    };

    void Work(const std::stop_token &Stop);
    bool WaitForJob(std::unique_lock<std::mutex> &Lock, const std::stop_token &Stop);

    std::mutex Mutex;
    std::condition_variable_any JobAdded;
    std::deque<Job> Queue;

    std::size_t UsedBytes = 0;
    std::size_t JobCount = 0;

    std::vector<std::jthread> Threads;
};
}
