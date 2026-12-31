#pragma once

#include "JumpGraph.hpp"

#include <vector>

namespace Astra
{
struct GraphLoop
{
    unsigned Header;
    unsigned Parent = None;
    unsigned Next = None;
    bool IsForLoop = false;
    std::vector<unsigned> After;
    std::vector<unsigned> Blocks;
};

class GraphLoops
{
public:
    GraphLoops(const JumpGraph &Graph, AnalysisBudget &Budget);

    EdgeList Edges;
    EdgeList Sources;
    std::vector<unsigned> Order;
    std::vector<int> Dominators;
    EdgeList Children;

    std::vector<GraphLoop> Loops;
    std::vector<unsigned> HeaderOf;

    bool IsBackward(unsigned From, unsigned To) const
    {
        return Order[To] <= Order[From];
    }

    bool HasOneSource(unsigned Block) const
    {
        return ForwardSources[Block] == 1;
    }

    bool IsAfterLoop(unsigned Block) const
    {
        return IsMoved[Block];
    }

    unsigned CountDominated(unsigned Block) const
    {
        return Leave[Block] - Enter[Block];
    }

private:
    const JumpGraph &Graph;
    AnalysisBudget &Budget;

    std::vector<unsigned> LoopOf;
    std::vector<unsigned> ForwardSources;
    std::vector<bool> IsMoved;
    std::vector<unsigned> MovedAfter;
    std::vector<unsigned> Enter;
    std::vector<unsigned> Leave;

    void NumberDominated();
    void FindLoops();
    void AddLoop(unsigned Header);
    unsigned OutermostLoop(unsigned Block) const;

    bool IsInLoop(unsigned Loop, unsigned Block) const;
    bool IsDominatedBy(unsigned Header, unsigned Block) const;
    bool CanMoveAfter(unsigned Loop, unsigned Block) const;
    std::vector<unsigned> FindMembers(unsigned Loop, const EdgeList &InnerLoops) const;
    void ChooseNext(unsigned Loop, const EdgeList &InnerLoops);
    void PlaceCodeAfterLoops();
};
}
