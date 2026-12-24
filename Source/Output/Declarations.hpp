#pragma once

#include "FunctionState.hpp"

#include <map>
#include <set>

namespace Astra
{
struct Declarations
{
    std::set<unsigned> AtTop;
    std::map<const StatementList *, std::set<unsigned>> InList;
};

Declarations PlanDeclarations(const FunctionState &Function, const StatementList &Statements);
}
