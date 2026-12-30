#include "GraphTools.hpp"

#include <algorithm>
#include <utility>

namespace Astra
{
EdgeList ReverseEdges(const EdgeList &Edges)
{
    EdgeList Reversed(Edges.size());
    for (unsigned Node = 0; Node < Edges.size(); ++Node)
        for (unsigned Next : Edges[Node])
            Reversed[Next].push_back(Node);
    return Reversed;
}

// Block order and dominators

std::vector<unsigned> ReversePostorder(const EdgeList &Edges, unsigned Root, AnalysisBudget &Budget)
{
    std::vector<unsigned> Order;
    std::vector<bool> Seen(Edges.size());
    std::vector<std::pair<unsigned, unsigned>> Stack{{Root, 0}};
    Seen[Root] = true;

    while (!Stack.empty())
    {
        Budget.Spend();
        auto &[Node, NextEdge] = Stack.back();
        if (NextEdge == Edges[Node].size())
        {
            Order.push_back(Node);
            Stack.pop_back();
            continue;
        }
        unsigned Target = Edges[Node][NextEdge++];
        if (!Seen[Target])
        {
            Seen[Target] = true;
            Stack.emplace_back(Target, 0);
        }
    }

    std::reverse(Order.begin(), Order.end());
    return Order;
}

std::vector<int> FindDominators(const EdgeList &Edges, const EdgeList &ReverseEdges, unsigned Root,
                                AnalysisBudget &Budget)
{
    std::vector<unsigned> Order = ReversePostorder(Edges, Root, Budget);
    std::vector<unsigned> Rank(Edges.size());
    for (unsigned Index = 0; Index < Order.size(); ++Index)
        Rank[Order[Index]] = Index;

    std::vector<int> Parent(Edges.size(), -1);
    Parent[Root] = int(Root);

    auto CommonDominator = [&](unsigned First, unsigned Second)
    {
        while (First != Second)
        {
            Budget.Spend();
            while (Rank[First] > Rank[Second])
            {
                Budget.Spend();
                First = unsigned(Parent[First]);
            }
            while (Rank[Second] > Rank[First])
            {
                Budget.Spend();
                Second = unsigned(Parent[Second]);
            }
        }
        return First;
    };

    bool Changed = true;
    while (Changed)
    {
        Changed = false;
        for (unsigned Node : Order)
        {
            Budget.Spend(1 + ReverseEdges[Node].size());
            if (Node == Root)
                continue;

            int Common = -1;
            for (unsigned Previous : ReverseEdges[Node])
            {
                if (Parent[Previous] == -1)
                    continue;
                Common = Common == -1 ? int(Previous) : int(CommonDominator(unsigned(Common), Previous));
            }
            if (Parent[Node] != Common)
            {
                Parent[Node] = Common;
                Changed = true;
            }
        }
    }
    return Parent;
}

// Nodes that can reach each other

std::vector<std::vector<unsigned>> CycleFinder::Find(const GraphRegion &Region)
{
    constexpr unsigned Finished = ~0u;

    RegionOf.resize(Edges.size());
    Order.resize(Edges.size());
    Lowest.resize(Edges.size());
    const unsigned Id = ++LastRegion;
    for (unsigned Node : Region.Nodes)
    {
        RegionOf[Node] = Id;
        Order[Node] = 0;
    }

    std::vector<std::vector<unsigned>> Cycles;
    std::vector<unsigned> Open;
    std::vector<std::pair<unsigned, unsigned>> Stack;
    unsigned Clock = 0;
    auto Enter = [&](unsigned Node)
    {
        Order[Node] = Lowest[Node] = ++Clock;
        Open.push_back(Node);
        Stack.emplace_back(Node, 0);
    };

    for (unsigned Start : Region.Nodes)
    {
        if (Order[Start])
            continue;
        Enter(Start);
        while (!Stack.empty())
        {
            Budget.Spend();
            auto &[Node, NextEdge] = Stack.back();
            if (NextEdge < Edges[Node].size())
            {
                const unsigned Target = Edges[Node][NextEdge++];
                if (Target == Region.Header || RegionOf[Target] != Id || Order[Target] == Finished)
                    continue;
                if (Order[Target])
                    Lowest[Node] = std::min(Lowest[Node], Order[Target]);
                else
                    Enter(Target);
                continue;
            }

            const unsigned Done = Node;
            Stack.pop_back();
            if (!Stack.empty())
                Lowest[Stack.back().first] = std::min(Lowest[Stack.back().first], Lowest[Done]);
            if (Lowest[Done] != Order[Done])
                continue;
            const auto First = std::find(Open.rbegin(), Open.rend(), Done).base() - 1;
            std::vector<unsigned> Cycle(First, Open.end());
            Open.erase(First, Open.end());
            for (unsigned Member : Cycle)
                Order[Member] = Finished;
            const auto &Next = Edges[Done];
            const bool IsLoop =
                Cycle.size() > 1 || (Done != Region.Header && std::ranges::find(Next, Done) != Next.end());
            if (IsLoop)
                Cycles.push_back(std::move(Cycle));
        }
    }
    std::reverse(Cycles.begin(), Cycles.end());
    return Cycles;
}
}
