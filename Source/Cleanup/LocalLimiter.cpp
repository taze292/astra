#include "LocalLimiter.hpp"

#include "Placeholders.hpp"
#include "VariableScopes.hpp"

#include <algorithm>
#include <iterator>

namespace Astra
{
namespace
{
constexpr std::size_t ManyLocals = 96;
constexpr std::size_t MaxVisibleLocals = 180;
constexpr unsigned MaxBlockNesting = 32;
constexpr std::size_t ChunkSize = 32;
constexpr std::size_t MinLocalsForChunks = 32;
constexpr unsigned MaxChunkRounds = 8;
constexpr std::size_t MaxDeclaredLocals = 180;

template <typename Visitor> void ForEachSymbol(const Statement &Current, const Visitor &Visit)
{
    ForEachInside(Current,
                  [&](const Statement &Inner)
                  {
                      for (unsigned SymbolId : FindSymbols(Inner.Text))
                          Visit(SymbolId);
                      for (unsigned SymbolId : Inner.OuterVariables)
                          Visit(SymbolId);
                      for (unsigned SymbolId : Inner.Targets)
                          Visit(SymbolId);
                  });
}

std::size_t CountMultiValueSymbols(const FunctionState &Function)
{
    std::size_t Count = Function.NeedsArguments ? 1 : 0;
    if (Function.NeedsResults)
        Count += Function.NeedsResultBase ? 2 : 1;
    return Count;
}

class LocalLimiter
{
public:
    explicit LocalLimiter(FunctionState &Function) : Function(Function) {}

    void Limit(StatementList &Statements)
    {
        FindLocals(Statements);
        AlwaysVisible = CountAlwaysVisible(Statements);
        if (MostVisible(Statements, AlwaysVisible) < MaxVisibleLocals)
            return;
        AddLifetimeBlocks(Statements, AlwaysVisible);
        for (unsigned Round = 0; Round < MaxChunkRounds; ++Round)
        {
            FindLocals(Statements);
            if (!AddChunks(Statements, AlwaysVisible))
                break;
        }
        FindLocals(Statements);
        MoveIntoTable(Statements, AlwaysVisible + 1);
    }

private:
    FunctionState &Function;
    std::size_t AlwaysVisible = 0;
    std::map<const StatementList *, std::set<unsigned>> LocalsOf;

    // Counting variables

    void FindLocals(const StatementList &Statements)
    {
        LocalsOf.clear();
        for (const auto &[SymbolId, List] : FindScopes(Statements))
        {
            const auto &Variable = Function.Program.Symbols[SymbolId];
            if (Variable.Owner == Function.Id && !Variable.IsParameter && !Variable.IsBoxed &&
                !Function.IsMultiValueSymbol(SymbolId))
                LocalsOf[List].insert(SymbolId);
        }
    }

    std::size_t CountAlwaysVisible(const StatementList &Statements) const
    {
        std::size_t Count = Function.Parameters.size() + CountMultiValueSymbols(Function);
        for (const auto &[SymbolId, List] : FindScopes(Statements))
        {
            const auto &Variable = Function.Program.Symbols[SymbolId];
            if (Variable.Owner == Function.Id && !Variable.IsParameter && Variable.IsBoxed &&
                !Function.IsMultiValueSymbol(SymbolId))
                ++Count;
        }
        return Count;
    }

    std::size_t MostVisible(const StatementList &List, std::size_t Visible) const
    {
        if (auto Locals = LocalsOf.find(&List); Locals != LocalsOf.end())
            Visible += Locals->second.size();
        std::size_t Most = Visible;
        for (const auto &Current : List)
        {
            Most = std::max(Most, MostVisible(Current.Body, Visible + LoopVariableCount(Current)));
            Most = std::max(Most, MostVisible(Current.ElseBody, Visible));
        }
        return Most;
    }

    static std::size_t LoopVariableCount(const Statement &Current)
    {
        return Current.Kind == StatementKind::For ? Current.Targets.size() : 0;
    }

    // Making blocks around variables

    void AddLifetimeBlocks(StatementList &List, std::size_t Visible)
    {
        if (List.empty())
            return;
        const auto &Locals = LocalsOf[&List];
        Visible += Locals.size();
        for (auto &Current : List)
        {
            AddLifetimeBlocks(Current.Body, Visible + LoopVariableCount(Current));
            AddLifetimeBlocks(Current.ElseBody, Visible);
        }
        if (Visible <= MaxVisibleLocals || Locals.empty() || List.size() < 2)
            return;
        Lifetimes Found = FindLifetimes(List, Locals);
        List = SplitByLifetime(List, Found, 0, List.size(), 0);
    }

    struct Lifetimes
    {
        std::vector<bool> StartsVariable;
        std::vector<std::size_t> LastUse;
    };

    Lifetimes FindLifetimes(const StatementList &List, const std::set<unsigned> &Locals) const
    {
        std::map<unsigned, std::size_t> FirstUse;
        Lifetimes Result{std::vector<bool>(List.size()), std::vector<std::size_t>(List.size())};
        auto &LastUse = Result.LastUse;
        for (std::size_t Index = 0; Index < List.size(); ++Index)
        {
            LastUse[Index] = Index;
            ForEachSymbol(List[Index],
                          [&](unsigned SymbolId)
                          {
                              if (!Locals.contains(SymbolId))
                                  return;
                              std::size_t First = FirstUse.emplace(SymbolId, Index).first->second;
                              Result.StartsVariable[First] = true;
                              LastUse[First] = Index;
                          });
        }

        for (std::size_t Index = List.size(); Index-- > 0;)
            for (std::size_t Inner = Index + 1; Inner <= LastUse[Index];)
            {
                Function.Program.Budget.Spend();
                LastUse[Index] = std::max(LastUse[Index], LastUse[Inner]);
                Inner = LastUse[Inner] + 1;
            }
        return Result;
    }

    StatementList SplitByLifetime(StatementList &List, const Lifetimes &Found, std::size_t Begin, std::size_t End,
                                  unsigned Nesting)
    {
        StatementList Result;
        for (std::size_t Index = Begin; Index < End;)
        {
            Function.Program.Budget.Spend();
            const std::size_t BlockEnd = Found.LastUse[Index] + 1;
            if (Found.StartsVariable[Index] && BlockEnd < End && Nesting < MaxBlockNesting)
            {
                Statement Block = MakeStatement(StatementKind::Block);
                Block.Body = SplitByLifetime(List, Found, Index, BlockEnd, Nesting + 1);
                Result.push_back(std::move(Block));
                Index = BlockEnd;
            }
            else
                Result.push_back(std::move(List[Index++]));
        }
        return Result;
    }

    bool AddChunks(StatementList &List, std::size_t Visible)
    {
        if (List.empty())
            return false;
        const auto &Locals = LocalsOf[&List];
        Visible += Locals.size();
        bool HasChanged = false;
        for (auto &Current : List)
        {
            HasChanged |= AddChunks(Current.Body, Visible + LoopVariableCount(Current));
            HasChanged |= AddChunks(Current.ElseBody, Visible);
        }
        if (Visible <= MaxVisibleLocals || Locals.size() < MinLocalsForChunks || List.size() < 2)
            return HasChanged;

        const std::size_t Size = std::min(ChunkSize, (List.size() + 1) / 2);
        if (CountShared(List, Locals, Size) == Locals.size())
            return HasChanged;
        StatementList Result;
        for (std::size_t Begin = 0; Begin < List.size(); Begin += Size)
        {
            auto First = List.begin() + std::ptrdiff_t(Begin);
            auto Last = List.begin() + std::ptrdiff_t(std::min(Begin + Size, List.size()));
            Statement Block = MakeStatement(StatementKind::Block);
            Block.Body.assign(std::make_move_iterator(First), std::make_move_iterator(Last));
            Result.push_back(std::move(Block));
        }
        List = std::move(Result);
        return true;
    }

    // Moving variables that do not fit into a table

    void MoveIntoTable(const StatementList &List, std::size_t Visible)
    {
        if (List.empty())
            return;
        const auto &Locals = LocalsOf[&List];
        const std::size_t Limit = Locals.size() > MinLocalsForChunks ? MaxVisibleLocals : MaxDeclaredLocals;
        std::size_t Kept = Locals.size();
        for (unsigned SymbolId : Locals)
        {
            const auto &Variable = Function.Program.Symbols[SymbolId];
            if (Visible + Kept <= Limit || Variable.IsCaptured || Variable.IsShared || Variable.IsClass)
                continue;
            AddToTable(SymbolId);
            --Kept;
        }
        for (const auto &Current : List)
        {
            MoveIntoTable(Current.Body, Visible + Kept + LoopVariableCount(Current));
            MoveIntoTable(Current.ElseBody, Visible + Kept);
        }
    }

    void AddToTable(unsigned SymbolId)
    {
        if (Function.LocalsTable == None)
            Function.LocalsTable = Function.Program.AddSymbol("Locals", Function.Id, {.MustKeep = true});
        Function.Program.Symbols[SymbolId].Table = Function.LocalsTable;
        Function.TableLocals.insert(SymbolId);
    }

    std::size_t CountShared(const StatementList &List, const std::set<unsigned> &Locals, std::size_t Size) const
    {
        std::map<unsigned, std::size_t> FirstChunk;
        std::set<unsigned> Shared;
        for (std::size_t Index = 0; Index < List.size(); ++Index)
        {
            Function.Program.Budget.Spend();
            const std::size_t Chunk = Index / Size;
            ForEachSymbol(List[Index],
                          [&](unsigned SymbolId)
                          {
                              if (Locals.contains(SymbolId) &&
                                  FirstChunk.emplace(SymbolId, Chunk).first->second != Chunk)
                                  Shared.insert(SymbolId);
                          });
        }
        return Shared.size();
    }
};
}

bool HasManyLocals(const FunctionState &Function, const StatementList &Statements)
{
    std::size_t Count = Function.Parameters.size() + Function.BoxedRegisters.size() + CountMultiValueSymbols(Function);
    ForEachStatement(Statements, [&](const Statement &Current) { Count += Current.Targets.size(); });
    return Function.UsesStateMachine || Count >= ManyLocals;
}

void LimitLocals(FunctionState &Function, StatementList &Statements)
{
    LocalLimiter(Function).Limit(Statements);
}
}
