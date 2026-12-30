#pragma once

#include "AnalysisBudget.hpp"
#include "Bytecode.hpp"

namespace Astra
{
struct LineRange
{
    unsigned First = 0;
    unsigned Last = 0;
};

bool RestoreUnrolledLoops(Prototype &Proto, const std::vector<LineRange> &OtherFunctions, AnalysisBudget &Budget);
}
