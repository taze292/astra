#pragma once

#include "AnalysisBudget.hpp"
#include "CodeBlocks.hpp"

namespace Astra
{
bool IsComplete(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, const std::vector<int> &Dominators);

void WriteCodeLayout(Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget, bool KeepsOrder = false);

void RestoreCodeLayout(Chunk &Parsed, std::size_t MaxWork, bool Simplifies);
}
