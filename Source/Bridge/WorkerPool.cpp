#include "WorkerPool.hpp"
#include "Memory.hpp"

#include <algorithm>
#include <chrono>

namespace Astra
{
namespace
{
constexpr unsigned MaxThreads = 16;
constexpr std::size_t MaxJobs = 128;
constexpr std::size_t MaxBytes = 256 * 1024 * 1024;
constexpr std::chrono::seconds TimeUntilIdle(2);
}

WorkerPool::WorkerPool()
{
    unsigned Count = std::clamp(std::thread::hardware_concurrency(), 1u, MaxThreads);
    for (unsigned Index = 0; Index < Count; ++Index)
        Threads.emplace_back([this](const std::stop_token &Stop) { Work(Stop); });
}

bool WorkerPool::Submit(std::size_t Size, std::function<void()> Run)
{
    {
        std::lock_guard Lock(Mutex);
        if (JobCount >= MaxJobs || Size > MaxBytes - UsedBytes)
            return false;
        Queue.push_back({Size, std::move(Run)});
        UsedBytes += Size;
        ++JobCount;
    }
    JobAdded.notify_one();
    return true;
}

void WorkerPool::Work(const std::stop_token &Stop)
{
    while (true)
    {
        Job Current;
        {
            std::unique_lock Lock(Mutex);
            if (!WaitForJob(Lock, Stop))
                return;
            Current = std::move(Queue.front());
            Queue.pop_front();
        }

        Current.Run();
        Current.Run = nullptr;

        std::lock_guard Lock(Mutex);
        UsedBytes -= Current.Size;
        --JobCount;
    }
}

bool WorkerPool::WaitForJob(std::unique_lock<std::mutex> &Lock, const std::stop_token &Stop)
{
    auto HasJob = [&]()
    {
        return !Queue.empty();
    };
    if (JobAdded.wait_for(Lock, Stop, TimeUntilIdle, HasJob))
        return true;

    Lock.unlock();
    ReleaseFreeMemory();
    Lock.lock();
    return JobAdded.wait(Lock, Stop, HasJob);
}
}
