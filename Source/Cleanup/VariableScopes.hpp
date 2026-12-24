#pragma once

#include "Statement.hpp"

#include <map>

namespace Astra
{
std::map<unsigned, const StatementList *> FindScopes(const StatementList &Statements);
}
