#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace Astra
{
std::string ReadFile(const std::filesystem::path &Path, std::size_t MaxSize);
void WriteFile(const std::filesystem::path &Path, const std::string &Text);

void WriteToConsole(const std::string &Text);
}
