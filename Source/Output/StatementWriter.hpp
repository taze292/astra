#pragma once

#include "Declarations.hpp"
#include "FunctionState.hpp"

#include <set>
#include <string>

namespace Astra
{
std::string WriteStatements(FunctionState &Function, const Declarations &Plan, const StatementList &Statements,
                            std::set<unsigned> &Declared, unsigned Indent);

void AddBlankLines(std::string &Text, const Options &Settings);
}
