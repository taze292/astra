#include "Astra/Decompiler.hpp"

#include <algorithm>
#include <atomic>
#include <thread>

namespace Astra
{
std::vector<BatchResult> DecompileBatch(std::span<const std::string_view> Inputs, const Options &Settings,
                                        unsigned Workers)
{
    ValidateOptions(Settings);
    if (Workers > 32)
        throw Error("Worker count must be 0..32");
    if (Workers == 0)
        Workers = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    Workers = unsigned(std::min<std::size_t>(Workers, Inputs.size()));

    std::vector<BatchResult> Results(Inputs.size());
    std::atomic<std::size_t> NextInput{0};

    auto Work = [&]
    {
        for (;;)
        {
            std::size_t Index = NextInput.fetch_add(1, std::memory_order_relaxed);
            if (Index >= Inputs.size())
                return;
            try
            {
                Results[Index].Output = Decompile(Inputs[Index], Settings);
            }
            catch (const std::exception &Failure)
            {
                Results[Index].Failure = Failure.what();
            }
        }
    };

    std::vector<std::jthread> Threads;
    for (unsigned Index = 1; Index < Workers; ++Index)
        Threads.emplace_back(Work);
    Work();
    Threads.clear();
    return Results;
}
}
