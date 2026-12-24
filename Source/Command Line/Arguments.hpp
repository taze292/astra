#pragma once

#include "Astra/Decompiler.hpp"
#include "BridgeServer.hpp"

#include <string>
#include <vector>

namespace Astra
{
enum class Mode
{
    Decompile,
    Disassemble,
    Batch,
    Bridge,
    Help,
    Version
};

struct Arguments
{
    Mode Action = Mode::Decompile;
    Options Settings;
    bool UseLowMemory = false;
    std::vector<std::string> Inputs;

    std::string Output;
    bool ShowStatistics = false;

    std::string OutputFolder;
    unsigned Jobs = 1;
    bool Overwrite = false;

    unsigned Port = DefaultBridgePort;
    bool UseTray = true;
    bool UseOwnWindow = false;
};

extern const char *const HelpText;

Arguments ParseArguments(const std::vector<std::string> &Words);
}
