#pragma once

#include "CodeBlocks.hpp"

namespace Astra
{
bool UntangleLoops(Prototype &Proto, std::vector<CodeBlock> &Blocks, RegisterSet &Unneeded, AnalysisBudget &Budget);
}
