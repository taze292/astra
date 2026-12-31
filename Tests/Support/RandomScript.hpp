#pragma once

#include <cstdint>
#include <string>

namespace Astra::Tests
{
struct ScriptSettings
{
    unsigned Statements = 12;
    unsigned MaxDepth = 4;
    bool UsesFunctions = true;
    bool UsesObjects = true;
};

// A script with random ifs, loops, and functions, for TraceBehavior
std::string MakeRandomScript(std::uint32_t Seed, const ScriptSettings &Settings);
}
