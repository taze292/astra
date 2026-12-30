#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Astra
{
bool StartsNewWord(std::string_view Text, std::size_t Position);

std::string SingularName(const std::string &Name);
std::string PluralName(const std::string &Name);

std::string CommonEnding(const std::string &Left, const std::string &Right);

std::string SetterTarget(std::string_view FunctionName);
std::string ProductName(std::string_view FunctionName);
}
