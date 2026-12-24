#pragma once

#include "FunctionState.hpp"

namespace Astra
{
bool HasManyLocals(const FunctionState &Function, const StatementList &Statements);

void LimitLocals(FunctionState &Function, StatementList &Statements);
}
