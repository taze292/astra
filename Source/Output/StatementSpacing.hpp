#pragma once

#include "Declarations.hpp"
#include "Statement.hpp"

#include <map>
#include <set>
#include <vector>

namespace Astra
{
using DeclarationPlaces = std::map<const Statement *, std::vector<unsigned>>;

std::vector<bool> FindParagraphStarts(const StatementList &List, const DeclarationPlaces &DeclaredBefore,
                                      const std::set<unsigned> &DeclaredOutside);
}
