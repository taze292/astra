#pragma once

#include "FunctionState.hpp"

#include <vector>

namespace Astra
{
class CodeCopies
{
public:
    explicit CodeCopies(FunctionState &Function);

    void Separate(StatementList &Statements, std::size_t FirstStatement, unsigned FirstNode, unsigned EndNode);

private:
    struct NodeRange
    {
        unsigned First = None;
        unsigned Last = 0;
    };

    FunctionState &Function;
    std::unordered_map<unsigned, NodeRange> Lifetimes;

    void FindLifetimes();
    template <typename Visitor> void AddLiveNodes(unsigned Register, const Visitor &Add) const;
    bool IsInside(unsigned SymbolId, unsigned FirstNode, unsigned EndNode) const;
    unsigned CopySymbol(unsigned SymbolId);
};
}
