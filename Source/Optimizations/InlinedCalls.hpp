#pragma once

#include "AnalysisBudget.hpp"
#include "Bytecode.hpp"

namespace Astra
{
bool RestoreInlinedCalls(Chunk &Parsed, std::size_t MaxCells, AnalysisBudget &Budget);
}
