#pragma once

#include "Statement.hpp"

#include <set>
#include <unordered_map>

namespace Astra
{
struct VariableUses
{
    std::unordered_map<unsigned, unsigned> Reads;
    std::unordered_map<unsigned, unsigned> Writes;
    std::set<unsigned> LoopVariables;

    unsigned ReadCount(unsigned SymbolId) const;
    unsigned WriteCount(unsigned SymbolId) const;

    bool IsUsedOnce(unsigned SymbolId) const;
};

VariableUses CountUses(const StatementList &Statements);
}
