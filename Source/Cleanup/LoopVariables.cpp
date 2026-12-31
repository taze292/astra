#include "LoopVariables.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "VariableUses.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
bool Contains(const std::vector<unsigned> &List, unsigned SymbolId)
{
    return std::ranges::find(List, SymbolId) != List.end();
}

class LoopVariableReuser
{
public:
    LoopVariableReuser(FunctionState &Function, const StatementList &Statements)
        : Function(Function), Statements(Statements)
    {
    }

    void Clean(Statement &Loop)
    {
        for (std::size_t Index = 0; Index < Loop.Body.size();)
        {
            const auto &Copy = Loop.Body[Index];
            const auto Variable = AsSymbol(Copy.Text);
            if (Copy.Kind != StatementKind::Assign || Copy.Targets.size() != 1 || !Variable ||
                !Contains(Loop.Targets, *Variable))
                return;
            if (CanReuse(Loop, *Variable, Copy.Targets[0]))
                Reuse(Loop, *Variable, Index);
            else
                ++Index;
        }
    }

private:
    FunctionState &Function;
    const StatementList &Statements;
    bool HasUses = false;
    VariableUses Uses;
    std::set<unsigned> OuterVariables;

    void FindUses()
    {
        if (HasUses)
            return;
        HasUses = true;
        Uses = CountUses(Statements);
        ForEachStatement(Statements, [&](const Statement &Current)
                         { OuterVariables.insert(Current.OuterVariables.begin(), Current.OuterVariables.end()); });
    }

    bool CanReuse(const Statement &Loop, unsigned Variable, unsigned Copy)
    {
        FindUses();
        constexpr unsigned HeaderAndCopy = 2;
        const auto &Copied = Function.Program.Symbols[Copy];
        const bool IsChanged = Uses.WriteCount(Copy) > 1 || Copied.IsShared;
        if (!IsChanged || Uses.ReadCount(Variable) != HeaderAndCopy || Copied.IsBoxed || Copied.IsParameter ||
            Copied.IsDebugName || OuterVariables.contains(Copy))
            return false;
        const VariableUses Inside = CountUses(Loop.Body);
        return Inside.ReadCount(Copy) == Uses.ReadCount(Copy) && Inside.WriteCount(Copy) == Uses.WriteCount(Copy);
    }

    void Reuse(Statement &Loop, unsigned Variable, std::size_t Index)
    {
        const unsigned Copy = Loop.Body[Index].Targets[0];
        Loop.Body.erase(Loop.Body.begin() + std::ptrdiff_t(Index));

        const std::string CopyText = SymbolPlaceholder(Copy);
        const std::string VariableText = SymbolPlaceholder(Variable);
        ForEachStatement(Loop.Body,
                         [&](Statement &Current)
                         {
                             ReplaceAll(Current.Text, CopyText, VariableText);
                             std::ranges::replace(Current.Targets, Copy, Variable);
                         });
        auto &Symbols = Function.Program.Symbols;
        Symbols[Variable].IsShared |= Symbols[Copy].IsShared;
        Symbols[Variable].IsCaptured |= Symbols[Copy].IsCaptured;
    }
};
}

void ReuseLoopVariables(FunctionState &Function, StatementList &Statements)
{
    LoopVariableReuser Reuser(Function, Statements);
    ForEachStatement(Statements,
                     [&](Statement &Current)
                     {
                         if (Current.Kind == StatementKind::For)
                             Reuser.Clean(Current);
                     });
}
}
