#include "CodeCopies.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"

#include <algorithm>

namespace Astra
{
CodeCopies::CodeCopies(FunctionState &Function) : Function(Function) {}

void CodeCopies::Separate(StatementList &Statements, std::size_t FirstStatement, unsigned FirstNode, unsigned EndNode)
{
    if (Lifetimes.empty())
        FindLifetimes();

    std::map<unsigned, unsigned> Copies;
    auto Rename = [&](unsigned SymbolId)
    {
        if (!Copies.contains(SymbolId))
            Copies[SymbolId] = IsInside(SymbolId, FirstNode, EndNode) ? CopySymbol(SymbolId) : SymbolId;
        return Copies[SymbolId];
    };
    for (std::size_t Index = FirstStatement; Index < Statements.size(); ++Index)
        ForEachInside(Statements[Index],
                      [&](Statement &Current)
                      {
                          Function.Program.Budget.Spend();
                          for (unsigned SymbolId : FindSymbols(Current.Text))
                              if (const unsigned Copy = Rename(SymbolId); Copy != SymbolId)
                                  ReplaceAll(Current.Text, SymbolPlaceholder(SymbolId), SymbolPlaceholder(Copy));
                          std::ranges::transform(Current.Targets, Current.Targets.begin(), Rename);
                          std::ranges::transform(Current.OuterVariables, Current.OuterVariables.begin(), Rename);
                      });
}

void CodeCopies::FindLifetimes()
{
    const auto &Proto = Function.Proto;
    Function.Program.Budget.Spend(Proto.Instructions.size() * Proto.StackSize);
    auto Add = [&](unsigned SymbolId, unsigned Node)
    {
        auto &Range = Lifetimes[SymbolId];
        Range.First = std::min(Range.First, Node);
        Range.Last = std::max(Range.Last, Node);
    };
    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
    {
        if (!Function.Flow.IsReachable(Node))
            continue;
        for (const auto &Written : Function.Symbols.WritesAt(Node))
            Add(Written.Value, Node);
    }
    for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
        AddLiveNodes(Register, Add);
}

template <typename Visitor> void CodeCopies::AddLiveNodes(unsigned Register, const Visitor &Add) const
{
    const auto Entries = Function.Symbols.EntriesOf(Register);
    for (std::size_t Index = 0; Index < Entries.size(); ++Index)
    {
        unsigned First = Entries[Index].Node;
        unsigned End =
            Index + 1 < Entries.size() ? Entries[Index + 1].Node : unsigned(Function.Proto.Instructions.size());
        auto IsLive = [&](unsigned Node)
        {
            return Function.Flow.IsReachable(Node) && Function.Flow.LiveIn[Node].test(Register);
        };
        while (First < End && !IsLive(First))
            ++First;
        while (First < End && !IsLive(End - 1))
            --End;
        if (First == End)
            continue;
        Add(Entries[Index].Value, First);
        Add(Entries[Index].Value, End - 1);
    }
}

bool CodeCopies::IsInside(unsigned SymbolId, unsigned FirstNode, unsigned EndNode) const
{
    const auto &Variable = Function.Program.Symbols[SymbolId];
    const auto Found = Lifetimes.find(SymbolId);
    return Found != Lifetimes.end() && !Variable.IsBoxed && FirstNode <= Found->second.First &&
           Found->second.Last < EndNode;
}

unsigned CodeCopies::CopySymbol(unsigned SymbolId)
{
    auto &Program = Function.Program;
    const Symbol Original = Program.Symbols[SymbolId];
    const unsigned Copy = Program.AddSymbol(Original.Name, Function.Id);
    Program.Symbols[Copy] = Original;
    Program.Exports.AddAlias(Copy, SymbolId);
    if (const auto Start = Function.DebugStarts.find(SymbolId); Start != Function.DebugStarts.end())
        Function.DebugStarts.emplace(Copy, unsigned(Start->second));
    return Copy;
}
}
