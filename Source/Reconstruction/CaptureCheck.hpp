#pragma once

#include "FunctionState.hpp"

namespace Astra
{
bool HasSafeCaptures(const FunctionState &Function, const StatementList &Statements);
}
