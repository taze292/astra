#pragma once

#include "Bytecode.hpp"
#include "GraphTools.hpp"

#include <vector>

namespace Astra
{
struct CodeBlock
{
    static constexpr unsigned None = ~0u;

    unsigned First = 0;
    unsigned End = 0;
    unsigned Next = None;
    unsigned Target = None;

    bool IsEmpty() const
    {
        return First == End;
    }
};

std::vector<CodeBlock> FindCodeBlocks(const Prototype &Proto);

void SkipEmptyBlocks(std::vector<CodeBlock> &Blocks);

EdgeList FindBlockEdges(const Prototype &Proto, const std::vector<CodeBlock> &Blocks);

Opcode OppositeJump(Opcode Op);
}
