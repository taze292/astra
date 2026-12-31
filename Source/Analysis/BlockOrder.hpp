#pragma once

#include "GraphTools.hpp"

#include <vector>

namespace Astra
{
class BlockOrder
{
public:
    BlockOrder(const EdgeList &Edges, const std::vector<int> &Dominators, AnalysisBudget &Budget);

    std::vector<unsigned> Find();

private:
    const EdgeList &Edges;
    const EdgeList Sources;
    const std::vector<int> &Dominators;
    AnalysisBudget &Budget;
    EdgeList Children;
    CycleFinder Cycles;

    std::vector<unsigned> RegionOf;
    std::vector<unsigned> GroupOf;
    std::vector<bool> IsLeavingPart;
    unsigned LastRegion = 0;
    std::vector<unsigned> Order;

    struct Group
    {
        GraphRegion Region;
        bool IsCycle = false;
        unsigned NextNode = 0;
        std::size_t NextEdge = 0;
        std::vector<unsigned> Edges = {};
    };

    unsigned FindHeader(const std::vector<unsigned> &Cycle, unsigned Region) const;
    unsigned FindMainExit(const std::vector<unsigned> &Cycle, unsigned Header, unsigned Region) const;
    void AddLeavingParts(GraphRegion &Cycle, unsigned Region);
    std::vector<unsigned> FindTargets(const Group &Current, unsigned Region) const;
    void KeepNodesOnce(std::vector<Group> &Groups);
    void Arrange(const GraphRegion &Region, unsigned Level);
};
}
