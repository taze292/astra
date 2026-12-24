#pragma once

#include "FunctionState.hpp"
#include "VariableUses.hpp"

namespace Astra
{
bool FoldTables(const FunctionState &Function, const VariableUses &Uses, StatementList &Statements);
}
