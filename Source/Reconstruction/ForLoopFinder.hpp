#pragma once

#include "FunctionState.hpp"

#include <vector>

namespace Astra
{
struct ForLoop
{
    unsigned Prepare;
    std::vector<unsigned> Tails;
    unsigned Body;
    unsigned Exit;
};

std::vector<ForLoop> FindForLoops(const FunctionState &Function);
}
