#include "LoopEntries.hpp"

#include "Placeholders.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned MaxChoicesInRow = 8;

class LoopEntryFixer
{
public:
    LoopEntryFixer(FunctionState &Function, JumpGraph &Graph)
        : Function(Function), Graph(Graph), Edges(Graph.FindEdges()), Sources(ReverseEdges(Edges)),
          CycleOf(Edges.size())
    {
    }

    void Run()
    {
        GraphRegion Everything{{}, None};
        for (unsigned Index = 0; Index < Graph.Blocks.size(); ++Index)
            if (Index == 0 || !Sources[Index].empty())
                Everything.Nodes.push_back(Index);

        std::vector<GraphRegion> Pending{std::move(Everything)};
        while (!Pending.empty())
        {
            const GraphRegion Region = std::move(Pending.back());
            Pending.pop_back();
            for (auto &Cycle : CycleFinder(Edges, Function.Program.Budget).Find(Region))
            {
                const unsigned Header = FindOnlyEntry(Cycle);
                Pending.push_back({std::move(Cycle), Header});
            }
        }
    }

private:
    FunctionState &Function;
    JumpGraph &Graph;
    EdgeList Edges;
    EdgeList Sources;

    std::vector<unsigned> CycleOf;
    unsigned LastCycle = 0;

    bool IsInCycle(unsigned Index) const
    {
        return CycleOf[Index] == LastCycle;
    }

    unsigned FindOnlyEntry(std::vector<unsigned> &Cycle)
    {
        ++LastCycle;
        for (unsigned Index : Cycle)
            CycleOf[Index] = LastCycle;

        auto CountInside = [&](unsigned Index)
        {
            Function.Program.Budget.Spend(1 + Sources[Index].size());
            return std::ranges::count_if(Sources[Index], [&](unsigned Source) { return IsInCycle(Source); });
        };
        std::vector<unsigned> Entries;
        for (unsigned Index : Cycle)
            if (CountInside(Index) < std::ptrdiff_t(Sources[Index].size()))
                Entries.push_back(Index);
        if (Entries.size() == 1)
            return Entries.front();
        std::ranges::sort(Entries);
        std::ranges::stable_sort(Entries, std::ranges::greater(), CountInside);
        while (AddInnerEntries(Cycle, Entries))
            continue;
        return AddEntry(Cycle, Entries);
    }

    bool AddInnerEntries(const std::vector<unsigned> &Cycle, std::vector<unsigned> &Entries) const
    {
        const auto Order = FindOrder(Entries);
        EdgeList Kept(Edges.size());
        for (unsigned Index : Cycle)
            for (unsigned Next : Edges[Index])
            {
                const bool IsEntry = std::ranges::find(Entries, Next) != Entries.end();
                if (IsInCycle(Next) && !(IsEntry && Order.at(Index) >= Order.at(Next)))
                    Kept[Index].push_back(Next);
            }

        const EdgeList KeptSources = ReverseEdges(Kept);
        const std::size_t KnownCount = Entries.size();
        for (const auto &Inner : CycleFinder(Kept, Function.Program.Budget).Find({Cycle, None}))
        {
            const std::set<unsigned> Members(Inner.begin(), Inner.end());
            std::vector<unsigned> Found;
            for (unsigned Index : Inner)
                if (std::ranges::find(Entries, Index) != Entries.end() ||
                    std::ranges::any_of(KeptSources[Index], [&](unsigned Source) { return !Members.contains(Source); }))
                    Found.push_back(Index);
            if (Found.size() < 2)
                continue;
            for (unsigned Index : Found)
                if (std::ranges::find(Entries, Index) == Entries.end())
                    Entries.push_back(Index);
        }
        return Entries.size() > KnownCount;
    }

    // A loop that starts by choosing where to go

    unsigned AddBlock(std::vector<unsigned> &Cycle, bool IsInside)
    {
        const auto Index = unsigned(Graph.Blocks.size());
        Graph.Blocks.emplace_back();
        CycleOf.push_back(IsInside ? LastCycle : 0);
        if (IsInside)
            Cycle.push_back(Index);
        return Index;
    }

    unsigned AddEntry(std::vector<unsigned> &Cycle, const std::vector<unsigned> &Entries)
    {
        const auto Order = FindOrder(Entries);
        const unsigned Choice = Function.Program.AddSymbol("NextStep", Function.Id, {.MustKeep = true});
        const unsigned Header = AddBlock(Cycle, true);
        for (unsigned Index : Entries)
        {
            const auto &Nodes = Graph.Blocks[Index].FirstNodes;
            Graph.Blocks[Header].FirstNodes.insert(Graph.Blocks[Header].FirstNodes.end(), Nodes.begin(), Nodes.end());
        }

        for (unsigned Number = 0; Number < Entries.size(); ++Number)
        {
            const unsigned Entry = Entries[Number];
            for (unsigned Source : std::set<unsigned>(Sources[Entry].begin(), Sources[Entry].end()))
                if (!IsInCycle(Source) || Order.at(Source) >= Order.at(Entry))
                    GoThrough(Cycle, Source, Entry, MakeAssignment(Choice, std::to_string(Number + 1)), Header);
        }

        AddChoice(Cycle, Header, {SymbolPlaceholder(Choice), Entries}, 0, unsigned(Entries.size()));
        Edges = Graph.FindEdges();
        Sources = ReverseEdges(Edges);
        return Header;
    }

    struct EntryChoice
    {
        std::string Variable;
        const std::vector<unsigned> &Entries;
    };

    void AddChoice(std::vector<unsigned> &Cycle, unsigned Block, const EntryChoice &Choice, unsigned First,
                   unsigned Last)
    {
        const bool IsShort = Last - First <= MaxChoicesInRow;
        const unsigned Middle = IsShort ? First + 1 : (First + Last) / 2;
        auto AddSide = [&](unsigned Start, unsigned End)
        {
            if (End - Start == 1)
                return Choice.Entries[Start];
            const unsigned Side = AddBlock(Cycle, true);
            AddChoice(Cycle, Side, Choice, Start, End);
            return Side;
        };
        const unsigned Target = AddSide(First, Middle);
        const unsigned Next = AddSide(Middle, Last);

        auto &Current = Graph.Blocks[Block];
        Current.End = BlockEnd::Branch;
        Current.Condition = Choice.Variable + (IsShort ? " == " : " <= ") + std::to_string(Middle);
        Current.Target = Target;
        Current.Next = Next;
    }

    std::map<unsigned, unsigned> FindOrder(const std::vector<unsigned> &Entries) const
    {
        std::map<unsigned, unsigned> Order;
        std::vector<std::pair<unsigned, std::size_t>> Stack;
        auto Clock = unsigned(Edges.size());
        for (unsigned Entry : Entries)
        {
            if (Order.emplace(Entry, 0).second)
                Stack.emplace_back(Entry, 0);
            while (!Stack.empty())
            {
                Function.Program.Budget.Spend();
                auto &[Index, NextEdge] = Stack.back();
                if (NextEdge == Edges[Index].size())
                {
                    Order[Index] = --Clock;
                    Stack.pop_back();
                    continue;
                }
                const unsigned Next = Edges[Index][NextEdge++];
                if (IsInCycle(Next) && Order.emplace(Next, 0).second)
                    Stack.emplace_back(Next, 0);
            }
        }
        return Order;
    }

    void GoThrough(std::vector<unsigned> &Cycle, unsigned Source, unsigned Entry, const Statement &Choice,
                   unsigned Header)
    {
        if (Graph.Blocks[Source].End == BlockEnd::Jump && !Graph.Blocks[Source].StartsLoopBody)
        {
            Graph.Blocks[Source].Statements.push_back(Choice);
            Graph.Blocks[Source].Next = Header;
            return;
        }
        for (auto Slot : {&JumpBlock::Target, &JumpBlock::Next})
        {
            if (Graph.Blocks[Source].*Slot != Entry)
                continue;
            const unsigned Index = AddBlock(Cycle, IsInCycle(Source));
            Graph.Blocks[Index].Statements.push_back(Choice);
            Graph.Blocks[Index].Next = Header;
            Graph.Blocks[Index].FirstNodes = Graph.Blocks[Entry].FirstNodes;
            Graph.Blocks[Source].*Slot = Index;
        }
    }
};
}

void GiveLoopsOneEntry(FunctionState &Function, JumpGraph &Graph)
{
    LoopEntryFixer(Function, Graph).Run();
}
}
