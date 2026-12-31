#include "Declarations.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "VariableScopes.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
bool CanDeclare(const Statement &Current, unsigned SymbolId)
{
    if (std::find(Current.Targets.begin(), Current.Targets.end(), SymbolId) == Current.Targets.end())
        return false;
    if (Current.Kind == StatementKind::For || Current.Kind == StatementKind::Class)
        return true;
    return Current.Kind == StatementKind::Assign &&
           (IsFunctionValue(Current.Text) || Current.Text.find(SymbolPlaceholder(SymbolId)) == std::string::npos);
}
}

Declarations PlanDeclarations(const FunctionState &Function, const StatementList &Statements)
{
    Declarations Plan;
    const auto Scopes = FindScopes(Statements);
    for (const auto &[SymbolId, List, FirstUse] : Scopes)
    {
        const auto &Variable = Function.Program.Symbols[SymbolId];
        if (Variable.Owner != Function.Id || Variable.IsParameter || Variable.Table != None)
            continue;
        if (Variable.IsBoxed)
        {
            Plan.AtTop.insert(SymbolId);
            continue;
        }
        if (!CanDeclare((*List)[FirstUse], SymbolId))
            Plan.InList[List].insert(SymbolId);
    }

    if (Function.UsesStateMachine)
    {
        const auto &Outermost = Plan.InList[&Statements];
        Plan.AtTop.insert(Outermost.begin(), Outermost.end());
        for (unsigned SymbolId : Function.Registers)
            if (Scopes.Find(SymbolId) && !Function.Program.Symbols[SymbolId].IsParameter)
                Plan.AtTop.insert(SymbolId);
    }
    return Plan;
}
}
