#pragma once

#include "AnalysisBudget.hpp"
#include "CodeBlocks.hpp"

namespace Astra
{
void MergeSameBlocks(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget);
}
