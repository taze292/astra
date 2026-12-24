#pragma once

#include "ProgramState.hpp"
#include "Statement.hpp"

namespace Astra
{
bool CleanUpBranches(const ProgramState &Program, StatementList &Statements);
}
