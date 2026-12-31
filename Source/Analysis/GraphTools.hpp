#pragma once

#include "AnalysisBudget.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace Astra
{
using EdgeList = std::vector<std::vector<unsigned>>;

class FixedEdges
{
public:
    std::vector<unsigned> Starts{0};
    std::vector<unsigned> Targets;

    std::size_t size() const
    {
        return Starts.size() - 1;
    }

    std::span<const unsigned> operator[](std::size_t Node) const
    {
        return {Targets.data() + Starts[Node], Starts[Node + 1] - Starts[Node]};
    }

    void Add(unsigned Target)
    {
        Targets.push_back(Target);
    }

    void FinishNode()
    {
        Starts.push_back(unsigned(Targets.size()));
    }
};

EdgeList ReverseEdges(const EdgeList &Edges);
FixedEdges ReverseEdges(const FixedEdges &Edges);

template <typename Graph>
std::vector<unsigned> ReversePostorder(const Graph &Edges, unsigned Root, AnalysisBudget &Budget);

template <typename Graph>
std::vector<int> FindDominators(const Graph &Edges, const Graph &ReverseEdges, unsigned Root, AnalysisBudget &Budget);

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
