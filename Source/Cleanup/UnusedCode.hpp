#pragma once

#include "FunctionState.hpp"

namespace Astra
{
void RemoveUnreachableCode(StatementList &Statements);

bool RemoveDeadVariables(FunctionState &Function, StatementList &Statements);
void ReturnValuesDirectly(FunctionState &Function, StatementList &Statements);

void RemoveUnusedAssignments(FunctionState &Function, StatementList &Statements);

void MarkUnusedLoopVariables(FunctionState &Function, const StatementList &Statements);
}
