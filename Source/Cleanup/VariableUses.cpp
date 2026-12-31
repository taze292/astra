#include "VariableUses.hpp"

#include "Placeholders.hpp"

namespace Astra
{
VariableUses CountUses(const StatementList &Statements)
{
    VariableUses Uses;
    ForEachStatement(Statements,
                     [&](const Statement &Current)
                     {
                         ForEachSymbolIn(Current.Text, [&](unsigned SymbolId) { ++Uses.Counts[SymbolId].Reads; });
                         for (unsigned SymbolId : Current.Targets)
                         {
                             auto &Counts = Uses.Counts[SymbolId];
                             ++Counts.Writes;
                             Counts.IsLoopVariable |= Current.Kind == StatementKind::For;
                         }
                     });
    return Uses;
}
}
