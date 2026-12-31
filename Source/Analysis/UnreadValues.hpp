#pragma once

#include "AnalysisBudget.hpp"
#include "CodeBlocks.hpp"

#include <set>

namespace Astra
{
std::set<unsigned> RemoveUnreadValues(Prototype &Proto, std::vector<CodeBlock> &Blocks, RegisterSet Removable,
                                      const std::set<unsigned> &FreedCalls, AnalysisBudget &Budget);

bool MayHaveUnreadValues(const Prototype &Proto);
}
