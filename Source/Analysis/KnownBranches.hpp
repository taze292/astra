#pragma once

#include "AnalysisBudget.hpp"
#include "CodeBlocks.hpp"

namespace Astra
{
void RemoveKnownBranches(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget);

void SeparateDeadCode(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget);
}
