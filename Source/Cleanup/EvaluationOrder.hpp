#pragma once

#include <set>
#include <string>

namespace Astra
{
bool RunsCodeBefore(const std::string &TextBefore, const std::set<std::string> &ImportPaths);
}
