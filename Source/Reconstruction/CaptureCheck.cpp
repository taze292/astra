#include "CaptureCheck.hpp"

#include "Placeholders.hpp"
#include "VariableScopes.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
class CaptureCheck
{
public:
    CaptureCheck(const FunctionState &Function, const StatementList &Statements)
        : Function(Function), Scopes(FindScopes(Statements))
    {
    }

    bool IsSafe(const StatementList &List)
    {
        Usage Everything;
        return VisitList(List, Everything);
    }

private:
    struct Usage
    {
        std::set<unsigned> Captured;
        std::set<unsigned> Assigned;
    };

    const FunctionState &Function;
    const std::map<unsigned, const StatementList *> Scopes;
    std::set<const StatementList *> OpenLists;

    bool IsCaptured(unsigned SymbolId) const
    {
        const auto &Variable = Function.Program.Symbols[SymbolId];
        return Variable.Owner == Function.Id && !Variable.IsBoxed && !Function.IsMultiValueSymbol(SymbolId) &&
               (Variable.IsShared || Variable.IsCaptured);
    }

    bool VisitList(const StatementList &List, Usage &Outer)
    {
        OpenLists.insert(&List);
        for (const auto &Current : List)
        {
            if (Current.Kind == StatementKind::Class || Current.Text.find("function(") != std::string::npos)
                for (unsigned SymbolId : FindSymbols(Current.Text))
                    if (IsCaptured(SymbolId))
                        Outer.Captured.insert(SymbolId);
            Usage Inner;
            Usage &Inside = IsLoop(Current.Kind) ? Inner : Outer;
            for (unsigned SymbolId : Current.Targets)
                if (IsCaptured(SymbolId) && !IsLoop(Current.Kind))
                    Outer.Assigned.insert(SymbolId);
            if (!VisitList(Current.Body, Inside) || !VisitList(Current.ElseBody, Inside))
                return false;
            if (!IsLoop(Current.Kind))
                continue;
            for (unsigned SymbolId : Current.Targets)
                Inner.Assigned.erase(SymbolId);
            if (!IsSafeLoop(Current, Inner))
                return false;
            Outer.Captured.merge(Inner.Captured);
            Outer.Assigned.merge(Inner.Assigned);
        }
        OpenLists.erase(&List);
        return true;
    }

    bool IsSafeLoop(const Statement &Loop, const Usage &Inside) const
    {
        for (unsigned SymbolId : Inside.Captured)
        {
            const bool IsKept = std::ranges::find(Loop.OuterVariables, SymbolId) != Loop.OuterVariables.end();
            if (Inside.Assigned.contains(SymbolId) && !IsKept && OpenLists.contains(Scopes.at(SymbolId)))
                return false;
        }
        return true;
    }
};
}

bool HasSafeCaptures(const FunctionState &Function, const StatementList &Statements)
{
    return CaptureCheck(Function, Statements).IsSafe(Statements);
}
}
