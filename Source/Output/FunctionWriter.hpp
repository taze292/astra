#pragma once

#include "FunctionState.hpp"

#include <string>

namespace Astra
{
std::string WriteFunctionBody(FunctionState &Function, const StatementList &Statements);
}
