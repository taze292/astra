#include "ToolSupport.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <vector>

namespace Astra::Tools
{
std::string ReadFile(const std::filesystem::path &Path)
{
    std::ifstream File(Path, std::ios::binary);
    if (!File)
        throw std::runtime_error("Cannot open " + Path.string());
    return std::string(std::istreambuf_iterator<char>(File), {});
}

void WriteFile(const std::filesystem::path &Path, std::string_view Text)
{
    if (Path.has_parent_path())
        std::filesystem::create_directories(Path.parent_path());
    std::ofstream File(Path, std::ios::binary);
    File.write(Text.data(), std::streamsize(Text.size()));
    File.close();
    if (!File)
        throw std::runtime_error("Cannot write " + Path.string());
}

unsigned ParseNumber(const std::string &Text, unsigned Minimum, unsigned Maximum)
{
    const bool HasOnlyDigits =
        !Text.empty() && Text.size() < 10 &&
        std::all_of(Text.begin(), Text.end(), [](char Letter) { return Letter >= '0' && Letter <= '9'; });
    const unsigned long Value = HasOnlyDigits ? std::stoul(Text) : 0;
    if (!HasOnlyDigits || Value < Minimum || Value > Maximum)
        throw std::runtime_error("Expected a number from " + std::to_string(Minimum) + " to " +
                                 std::to_string(Maximum) + " instead of " + Text);
    return unsigned(Value);
}

double MeasureTime(const std::function<void()> &Action)
{
    const auto Start = std::chrono::steady_clock::now();
    Action();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Start).count();
}

void RunInParallel(std::size_t Count, unsigned Threads, const std::function<void(std::size_t)> &Action)
{
    std::atomic<std::size_t> Next = 0;
    auto Work = [&]()
    {
        for (std::size_t Index = Next++; Index < Count; Index = Next++)
            Action(Index);
    };

    std::vector<std::jthread> Workers;
    for (unsigned Index = 1; Index < Threads; ++Index)
        Workers.emplace_back(Work);
    Work();
}

unsigned DefaultThreadCount()
{
    return std::max(1u, std::thread::hardware_concurrency());
}
}
