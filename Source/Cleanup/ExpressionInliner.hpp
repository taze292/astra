#pragma once

#include "FunctionState.hpp"
#include "VariableUses.hpp"

namespace Astra
{
bool InlineExpressions(FunctionState &Function, VariableUses &Uses, StatementList &Statements);
}
