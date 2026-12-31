#pragma once

#include "Statement.hpp"
#include "SymbolMap.hpp"

namespace Astra
{
struct UseCounts
{
    unsigned Reads = 0;
    unsigned Writes = 0;
    bool IsLoopVariable = false;
};

struct VariableUses
{
    SymbolMap<UseCounts> Counts;

    UseCounts CountsOf(unsigned SymbolId) const
    {
        const auto *Found = Counts.Find(SymbolId);
        return Found ? *Found : UseCounts{};
    }

    unsigned ReadCount(unsigned SymbolId) const
    {
        return CountsOf(SymbolId).Reads;
    }

    unsigned WriteCount(unsigned SymbolId) const
    {
        return CountsOf(SymbolId).Writes;
    }

    bool IsUsedOnce(unsigned SymbolId) const
    {
        const auto Found = CountsOf(SymbolId);
        return Found.Reads == 1 && Found.Writes == 1;
    }
};

VariableUses CountUses(const StatementList &Statements);
}
