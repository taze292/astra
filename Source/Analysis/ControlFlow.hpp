#pragma once

#include "AnalysisBudget.hpp"
#include "Bytecode.hpp"
#include "GraphTools.hpp"

#include <vector>

namespace Astra
{
class ControlFlow
{
public:
    FixedEdges Successors;
    FixedEdges Predecessors;

    std::vector<int> Dominators;
    std::vector<int> PostDominators;

    std::vector<RegisterSet> LiveIn;

    std::vector<unsigned> Blocks;

    ControlFlow(const Prototype &Proto, std::size_t MaxCells, AnalysisBudget &Budget);

    bool IsReachable(unsigned Node) const
    {
        return Dominators[Node] >= 0;
    }

    bool Dominates(unsigned First, unsigned Node) const
    {
        return Tree.Dominates(First, Node);
    }

private:
    DominatorTree Tree;

    void FindEdgesAndBlocks(const Prototype &Proto);
    std::vector<RegisterSet> FindSharedRegisters(const Prototype &Proto, AnalysisBudget &Budget) const;
    void FindLiveRegisters(const Prototype &Proto, AnalysisBudget &Budget);
};
}
