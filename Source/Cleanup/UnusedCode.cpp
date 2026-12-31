#include "UnusedCode.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "SymbolMap.hpp"

#include <algorithm>
#include <map>
#include <queue>
#include <unordered_map>

namespace Astra
{
namespace
{
// Finding unused assignments

class UnusedAssignmentFinder
{
public:
    explicit UnusedAssignmentFinder(FunctionState &Function) : Function(Function) {}

    std::set<const Statement *> Find(const StatementList &Statements)
    {
        ForEachStatement(Statements, [&](const Statement &Current) { AddStatement(Current); });
        while (!Pending.empty())
        {
            const Statement *Current = Pending.front();
            Pending.pop();
            if (!Unused.contains(Current) && IsUnused(*Current))
                Remove(*Current);
        }
        return std::move(Unused);
    }

private:
    FunctionState &Function;
    SymbolMap<unsigned> ReadCounts;
    std::unordered_map<unsigned, std::vector<const Statement *>> Assignments;
    std::queue<const Statement *> Pending;
    std::set<const Statement *> Unused;

    void AddStatement(const Statement &Current)
    {
        ForEachSymbolIn(Current.Text, [&](unsigned SymbolId) { ++ReadCounts[SymbolId]; });
        if (Current.Kind != StatementKind::Assign || !Current.IsPure || Current.Targets.empty())
            return;
        Pending.push(&Current);
        for (unsigned SymbolId : Current.Targets)
            Assignments[SymbolId].push_back(&Current);
    }

    bool IsUnused(const Statement &Current)
    {
        return std::all_of(Current.Targets.begin(), Current.Targets.end(),
                           [&](unsigned SymbolId) { return ReadCounts[SymbolId] == 0; });
    }

    void Remove(const Statement &Current)
    {
        Unused.insert(&Current);
        Function.Program.Budget.Spend();
        for (unsigned SymbolId : FindSymbols(Current.Text))
            if (--ReadCounts[SymbolId] == 0)
                for (const Statement *Other : Assignments[SymbolId])
                    Pending.push(Other);
    }
};

// Finding variables that nothing reads

class DeadVariableFinder
{
public:
    explicit DeadVariableFinder(FunctionState &Function) : Symbols(Function.Program.Symbols) {}

    std::set<const Statement *> Find(const StatementList &Statements)
    {
        ForEachStatement(Statements, [&](const Statement &Current) { AddStatement(Current); });
        for (const auto &[SymbolId, Writes] : Assignments)
            if (!IsKept.contains(SymbolId))
                Numbers.insert(SymbolId);
        for (bool HasChanged = true; HasChanged;)
            HasChanged = std::erase_if(Numbers, [&](unsigned SymbolId) { return !HasOnlyNumbers(SymbolId); }) != 0;

        std::set<const Statement *> Dead;
        for (const auto &[SymbolId, Writes] : Assignments)
            if (IsDead(SymbolId, Writes))
                Dead.insert(Writes.begin(), Writes.end());
        return Dead;
    }

private:
    const std::vector<Symbol> &Symbols;
    std::map<unsigned, std::vector<const Statement *>> Assignments;
    SymbolMap<unsigned> ReadCounts;
    std::set<unsigned> IsKept;
    std::set<unsigned> Numbers;

    void AddStatement(const Statement &Current)
    {
        IsKept.insert(Current.OuterVariables.begin(), Current.OuterVariables.end());
        const bool IsSimple = Current.Kind == StatementKind::Assign && Current.Targets.size() == 1 &&
                              Current.Body.empty() && Current.Fields.empty() && !Current.HasAllValues;
        ForEachSymbolIn(Current.Text,
                        [&](unsigned SymbolId)
                        {
                            if (!IsSimple || SymbolId != Current.Targets[0])
                                ++ReadCounts[SymbolId];
                        });
        if (!IsSimple)
        {
            IsKept.insert(Current.Targets.begin(), Current.Targets.end());
            return;
        }
        const auto &Variable = Symbols[Current.Targets[0]];
        if (Variable.IsBoxed || Variable.IsShared || Variable.IsCaptured)
            IsKept.insert(Current.Targets[0]);
        Assignments[Current.Targets[0]].push_back(&Current);
    }

    bool HasOnlyNumbers(unsigned SymbolId) const
    {
        return !Symbols[SymbolId].IsParameter &&
               std::ranges::all_of(Assignments.at(SymbolId),
                                   [&](const Statement *Write) { return IsNumber(Write->Text); });
    }

    bool IsNumber(const std::string &Text) const
    {
        bool HasDigit = false;
        for (std::size_t Position = 0; Position < Text.size(); ++Position)
        {
            const char Character = Text[Position];
            if (Character == SymbolStart)
            {
                const std::size_t End = Text.find(SymbolEnd, Position);
                const auto SymbolId = AsSymbol(Text.substr(Position, End - Position + 1));
                if (!SymbolId || !Numbers.contains(*SymbolId))
                    return false;
                Position = End;
                HasDigit = true;
                continue;
            }
            const bool IsDigit = Character >= '0' && Character <= '9';
            HasDigit |= IsDigit;
            if (!IsDigit && std::string_view(" .+-*/%()").find(Character) == std::string_view::npos)
                return false;
        }
        return HasDigit && Text.find("..") == std::string::npos;
    }

    bool IsDead(unsigned SymbolId, const std::vector<const Statement *> &Writes) const
    {
        if (IsKept.contains(SymbolId) || ReadCounts.Find(SymbolId))
            return false;
        const std::string &First = Writes.front()->Text;
        const bool IsNamedConstant =
            Symbols[SymbolId].IsDebugName && Writes.size() == 1 && IsLiteral(First) && First != "nil" && First != "{}";
        return !IsNamedConstant &&
               std::ranges::all_of(Writes, [&](const Statement *Write) { return HasNoEffect(Write->Text); });
    }

    bool HasNoEffect(const std::string &Text) const
    {
        return IsLiteral(Text) || AsSymbol(Text) || IsNumber(Text);
    }
};

void RemoveStatements(StatementList &List, const std::set<const Statement *> &Removed)
{
    for (auto &Current : List)
    {
        RemoveStatements(Current.Body, Removed);
        RemoveStatements(Current.ElseBody, Removed);
    }
    std::erase_if(List, [&](const Statement &Current) { return Removed.contains(&Current); });
}
}

// The cleanups

bool RemoveDeadVariables(FunctionState &Function, StatementList &Statements)
{
    bool HasChanged = false;
    while (true)
    {
        const auto Dead = DeadVariableFinder(Function).Find(Statements);
        if (Dead.empty())
            return HasChanged;
        RemoveStatements(Statements, Dead);
        HasChanged = true;
    }
}

void ReturnValuesDirectly(FunctionState &Function, StatementList &Statements)
{
    for (std::size_t Index = 0; Index < Statements.size(); ++Index)
    {
        auto &Current = Statements[Index];
        ReturnValuesDirectly(Function, Current.Body);
        ReturnValuesDirectly(Function, Current.ElseBody);
        if (Current.Kind != StatementKind::Return || Index == 0)
            continue;
        const auto Variable = AsSymbol(Current.Text);
        const auto &Value = Statements[Index - 1];
        if (!Variable || !Function.IsStable(*Variable) || Value.Kind != StatementKind::Assign ||
            Value.Targets != std::vector{*Variable} || !Value.Body.empty() || !Value.Fields.empty() ||
            Function.Program.Symbols[*Variable].IsCaptured || Value.IsCall || Value.HasAllValues)
            continue;
        const std::string Text = RemoveOuterParentheses(Value.Text);
        if (Text == "..." || (Text == Value.Text && Text.ends_with(')')))
            continue;
        Current.Text = Value.Text;
        Statements.erase(Statements.begin() + std::ptrdiff_t(Index) - 1);
        --Index;
    }
}

void RemoveUnreachableCode(StatementList &Statements)
{
    for (std::size_t Index = 0; Index < Statements.size(); ++Index)
    {
        RemoveUnreachableCode(Statements[Index].Body);
        RemoveUnreachableCode(Statements[Index].ElseBody);
        if (EndsList(Statements[Index].Kind))
            Statements.resize(Index + 1);
    }
}

void RemoveUnusedAssignments(FunctionState &Function, StatementList &Statements)
{
    auto Unused = UnusedAssignmentFinder(Function).Find(Statements);
    if (!Unused.empty())
        RemoveStatements(Statements, Unused);
}

void MarkUnusedLoopVariables(FunctionState &Function, const StatementList &Statements)
{
    ForEachStatement(Statements,
                     [&](const Statement &Current)
                     {
                         if (Current.Kind != StatementKind::For)
                             return;
                         for (unsigned SymbolId : Current.Targets)
                         {
                             auto &Variable = Function.Program.Symbols[SymbolId];
                             if (!Variable.IsDebugName && !MentionsSymbol(Current.Body, SymbolId))
                                 Variable.IsUnused = true;
                         }
                     });
}
}
