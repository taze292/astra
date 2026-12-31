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

struct FunctionLines
{
    std::vector<LineRange> Ranges;
    unsigned MainPrototype = 0;

    bool AreInAnotherFunction(unsigned Prototype, const LineRange &Lines) const;
};

bool RestoreUnrolledLoops(Chunk &Parsed, unsigned Prototype, const FunctionLines &Functions, AnalysisBudget &Budget);
}
