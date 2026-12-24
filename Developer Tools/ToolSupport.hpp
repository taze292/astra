#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace Astra::Tools
{
std::string ReadFile(const std::filesystem::path &Path);
void WriteFile(const std::filesystem::path &Path, std::string_view Text);

unsigned ParseNumber(const std::string &Text, unsigned Minimum, unsigned Maximum);

double MeasureTime(const std::function<void()> &Action);

void RunInParallel(std::size_t Count, unsigned Threads, const std::function<void(std::size_t)> &Action);

unsigned DefaultThreadCount();
}
