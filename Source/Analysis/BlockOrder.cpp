#include "BlockOrder.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned MaxLevel = 200;
constexpr unsigned None = ~0u;
}

BlockOrder::BlockOrder(const EdgeList &Edges, const std::vector<int> &Dominators, AnalysisBudget &Budget)
    : Edges(Edges), Sources(ReverseEdges(Edges)), Dominators(Dominators), Budget(Budget), Children(Edges.size()),
      Cycles(Edges, Budget), RegionOf(Edges.size()), GroupOf(Edges.size()), IsLeavingPart(Edges.size())
{
    for (unsigned Node = 1; Node < Edges.size(); ++Node)
        if (Dominators[Node] >= 0)
            Children[unsigned(Dominators[Node])].push_back(Node);
}

std::vector<unsigned> BlockOrder::Find()
{
    GraphRegion Everything{{}, None};
    for (unsigned Node = 0; Node < Edges.size(); ++Node)
        if (Dominators[Node] >= 0)
            Everything.Nodes.push_back(Node);
    Arrange(Everything, 0);
    return std::move(Order);
}

// Loops and the code that leaves them

unsigned BlockOrder::FindHeader(const std::vector<unsigned> &Cycle, unsigned Region) const
{
    unsigned Header = None;
    for (unsigned Node : Cycle)
    {
        const bool IsEntry =
            Node == 0 || std::ranges::any_of(Sources[Node],
                                             [&](unsigned Source)
                                             {
                                                 return Dominators[Source] >= 0 && (RegionOf[Source] != Region ||
                                                                                    GroupOf[Source] != GroupOf[Node]);
                                             });
        if (IsEntry && Node < Header)
            Header = Node;
    }
    return Header;
}

unsigned BlockOrder::FindMainExit(const std::vector<unsigned> &Cycle, unsigned Header, unsigned Region) const
{
    std::vector<unsigned> Exits;
    auto IsOutside = [&](unsigned Node)
    {
        return RegionOf[Node] != Region || GroupOf[Node] != GroupOf[Header];
    };
    for (unsigned Node : Cycle)
        for (unsigned Next : Edges[Node])
            if (IsOutside(Next) && std::ranges::find(Exits, Next) == Exits.end())
                Exits.push_back(Next);
    if (Exits.empty())
        return None;

    for (unsigned Source : Sources[Header])
        if (IsOutside(Source))
            for (unsigned Next : Edges[Source])
                if (std::ranges::find(Exits, Next) != Exits.end())
                    return Next;
    for (unsigned Exit : Exits)
        if (std::ranges::count_if(Sources[Exit], [&](unsigned Source) { return Dominators[Source] >= 0; }) > 1)
            return Exit;
    for (unsigned Next : Edges[Header])
        if (IsOutside(Next))
            return Next;
    return Exits.back();
}

void BlockOrder::AddLeavingParts(GraphRegion &Cycle, unsigned Region)
{
    const unsigned Id = GroupOf[Cycle.Header];
    const unsigned MainExit = FindMainExit(Cycle.Nodes, Cycle.Header, Region);
    std::vector<unsigned> Pending;
    for (unsigned Node : Cycle.Nodes)
        for (unsigned Next : Edges[Node])
        {
            const bool IsPart = Next != MainExit && RegionOf[Next] == Region && GroupOf[Next] != Id &&
                                Dominators[Next] == int(Node) && std::ranges::find(Pending, Next) == Pending.end();
            if (!IsPart)
                continue;
            IsLeavingPart[Next] = true;
            Pending.push_back(Next);
        }
    while (!Pending.empty())
    {
        const unsigned Node = Pending.back();
        Pending.pop_back();
        Budget.Spend();
        if (Node == MainExit || RegionOf[Node] != Region || GroupOf[Node] == Id)
            continue;
        GroupOf[Node] = Id;
        Cycle.Nodes.push_back(Node);
        Pending.insert(Pending.end(), Children[Node].begin(), Children[Node].end());
    }
}

// Putting the blocks in order

std::vector<unsigned> BlockOrder::FindTargets(const Group &Current, unsigned Region) const
{
    std::vector<unsigned> Early;
    std::vector<unsigned> Late;
    for (unsigned Node : Current.Region.Nodes)
        for (unsigned Next : Edges[Node])
            if (RegionOf[Next] == Region && GroupOf[Next] != GroupOf[Node])
                (IsLeavingPart[Next] ? Late : Early).push_back(Next);
    Early.insert(Early.end(), Late.begin(), Late.end());
    return Early;
}

// A cycle with several entries can lose some of its nodes to an earlier one

void BlockOrder::KeepNodesOnce(std::vector<Group> &Groups)
{
    for (unsigned Index = 0; Index < Groups.size(); ++Index)
    {
        auto &Region = Groups[Index].Region;
        std::erase_if(Region.Nodes, [&](unsigned Node) { return GroupOf[Node] != Index; });
        if (GroupOf[Region.Header] == Index)
            continue;
        for (unsigned Node : Region.Nodes)
            GroupOf[Node] = None;
        Region.Nodes.clear();
    }
}

void BlockOrder::Arrange(const GraphRegion &Region, unsigned Level)
{
    const unsigned Id = ++LastRegion;
    std::vector<Group> Groups;
    for (unsigned Node : Region.Nodes)
    {
        RegionOf[Node] = Id;
        GroupOf[Node] = None;
    }
    if (Level < MaxLevel)
        for (auto &Cycle : Cycles.Find(Region))
        {
            if (GroupOf[Cycle.front()] != None)
                continue;
            for (unsigned Node : Cycle)
                GroupOf[Node] = unsigned(Groups.size());
            Group Added;
            Added.IsCycle = true;
            Added.Region.Header = FindHeader(Cycle, Id);
            Added.Region.Nodes = std::move(Cycle);
            AddLeavingParts(Added.Region, Id);
            Groups.push_back(std::move(Added));
        }
    KeepNodesOnce(Groups);
    for (unsigned Node : Region.Nodes)
        if (GroupOf[Node] == None)
        {
            GroupOf[Node] = unsigned(Groups.size());
            Groups.push_back({{{Node}, Node}});
        }

    std::vector<unsigned> Finished;
    std::vector<bool> IsSeen(Groups.size());
    std::vector<unsigned> Stack;
    auto Enter = [&](unsigned Index)
    {
        if (IsSeen[Index])
            return;
        IsSeen[Index] = true;
        Groups[Index].Edges = FindTargets(Groups[Index], Id);
        Stack.push_back(Index);
    };
    Enter(GroupOf[Region.Header == None ? 0 : Region.Header]);
    while (!Stack.empty())
    {
        Budget.Spend();
        auto &Current = Groups[Stack.back()];
        if (Current.NextEdge < Current.Edges.size())
        {
            const unsigned Next = Current.Edges[Current.NextEdge++];
            if (Next != Region.Header)
                Enter(GroupOf[Next]);
            continue;
        }
        Finished.push_back(Stack.back());
        Stack.pop_back();
    }

    for (std::size_t Index = Finished.size(); Index-- > 0;)
    {
        const auto &Current = Groups[Finished[Index]];
        if (Current.IsCycle)
            Arrange(Current.Region, Level + 1);
        else
            Order.push_back(Current.Region.Header);
    }
}
}
