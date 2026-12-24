#pragma once

#include "FunctionState.hpp"

#include <string>

namespace Astra
{
StatementList BuildStateMachine(FunctionState &Function, const std::string &Reason);
}
