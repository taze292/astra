#include "VariableUses.hpp"

#include "Placeholders.hpp"

namespace Astra
{
namespace
{
unsigned FindCount(const std::unordered_map<unsigned, unsigned> &Counts, unsigned SymbolId)
{
    auto Found = Counts.find(SymbolId);
    return Found == Counts.end() ? 0 : Found->second;
}
}

unsigned VariableUses::ReadCount(unsigned SymbolId) const
{
    return FindCount(Reads, SymbolId);
}

unsigned VariableUses::WriteCount(unsigned SymbolId) const
{
    return FindCount(Writes, SymbolId);
}

bool VariableUses::IsUsedOnce(unsigned SymbolId) const
{
    return ReadCount(SymbolId) == 1 && WriteCount(SymbolId) == 1;
}

VariableUses CountUses(const StatementList &Statements)
{
    VariableUses Uses;
    ForEachStatement(Statements,
                     [&](const Statement &Current)
                     {
                         for (unsigned SymbolId : FindSymbols(Current.Text))
                             ++Uses.Reads[SymbolId];
                         for (unsigned SymbolId : Current.Targets)
                             ++Uses.Writes[SymbolId];
                         if (Current.Kind == StatementKind::For)
                             Uses.LoopVariables.insert(Current.Targets.begin(), Current.Targets.end());
                     });
    return Uses;
}
}
