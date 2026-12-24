#pragma once

#include "Astra/Decompiler.hpp"

#include <string>
#include <vector>

namespace Astra
{
int DecompileFiles(const std::vector<std::string> &Inputs, const std::string &OutputFolder, const Options &Settings,
                   unsigned Jobs, bool Overwrite);
}
