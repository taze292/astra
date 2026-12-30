#pragma once

#include "AnalysisBudget.hpp"

#include <vector>

namespace Astra
{
using EdgeList = std::vector<std::vector<unsigned>>;

EdgeList ReverseEdges(const EdgeList &Edges);

std::vector<unsigned> ReversePostorder(const EdgeList &Edges, unsigned Root, AnalysisBudget &Budget);

std::vector<int> FindDominators(const EdgeList &Edges, const EdgeList &ReverseEdges, unsigned Root,
                                AnalysisBudget &Budget);

struct GraphRegion
{
    std::vector<unsigned> Nodes;
    unsigned Header;
};

class CycleFinder
{
public:
    CycleFinder(const EdgeList &Edges, AnalysisBudget &Budget) : Edges(Edges), Budget(Budget) {}

    std::vector<std::vector<unsigned>> Find(const GraphRegion &Region);

private:
    const EdgeList &Edges;
    AnalysisBudget &Budget;

    std::vector<unsigned> RegionOf;
    std::vector<unsigned> Order;
    std::vector<unsigned> Lowest;
    unsigned LastRegion = 0;
};
}
