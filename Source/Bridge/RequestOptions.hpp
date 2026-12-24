#pragma once

#include "Astra/Decompiler.hpp"

#include <string_view>

namespace Astra
{
constexpr std::size_t MaxOptionTextSize = 4096;

void ApplyJsonOptions(Options &Settings, std::string_view Text);
void ApplyOptionList(Options &Settings, std::string_view Text);
}
