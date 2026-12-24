#pragma once

#include "FunctionState.hpp"

namespace Astra
{
bool UseCompoundAssignments(StatementList &Statements);

void RemoveEmptyStatements(FunctionState &Function, StatementList &Statements);

void CleanUpLoopEnds(StatementList &Statements);

void NameLoopVariables(FunctionState &Function, StatementList &Statements);

void NameModules(FunctionState &Function, const StatementList &Statements);
}
