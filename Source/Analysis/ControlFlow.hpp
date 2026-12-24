#pragma once

#include "AnalysisBudget.hpp"
#include "Bytecode.hpp"

#include <bitset>
#include <vector>

namespace Astra
{
using RegisterSet = std::bitset<256>;
using EdgeList = std::vector<std::vector<unsigned>>;

class ControlFlow
{
public:
    EdgeList Successors;
    EdgeList Predecessors;

    std::vector<int> Dominators;
    std::vector<int> PostDominators;

    std::vector<RegisterSet> LiveIn;

    std::vector<unsigned> Blocks;

    ControlFlow(const Prototype &Proto, std::size_t MaxCells, AnalysisBudget &Budget);

    bool IsReachable(unsigned Node) const
    {
        return Dominators[Node] >= 0;
    }

    bool Dominates(unsigned First, unsigned Node) const;

private:
    std::vector<unsigned> EnterOrder;
    std::vector<unsigned> ExitOrder;

    void FindEdgesAndBlocks(const Prototype &Proto);
    void NumberDominatorTree();
    std::vector<RegisterSet> FindSharedRegisters(const Prototype &Proto, AnalysisBudget &Budget) const;
    void FindLiveRegisters(const Prototype &Proto, AnalysisBudget &Budget);
};
}
