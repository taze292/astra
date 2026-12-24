#include "UnusedCode.hpp"

#include "Placeholders.hpp"

#include <algorithm>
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
    std::unordered_map<unsigned, unsigned> ReadCounts;
    std::unordered_map<unsigned, std::vector<const Statement *>> Assignments;
    std::queue<const Statement *> Pending;
    std::set<const Statement *> Unused;

    void AddStatement(const Statement &Current)
    {
        for (unsigned SymbolId : FindSymbols(Current.Text))
            ++ReadCounts[SymbolId];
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

// The three cleanups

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
