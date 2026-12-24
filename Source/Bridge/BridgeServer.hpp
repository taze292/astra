#pragma once

#include "Astra/Decompiler.hpp"

#include <string_view>

namespace Astra
{
constexpr unsigned DefaultBridgePort = 8877;

int RunBridge(unsigned Port, const Options &Settings, std::string_view Notice = {});
}
