#pragma once

#include "FunctionState.hpp"
#include "GraphTools.hpp"

#include <string>
#include <vector>

namespace Astra
{
enum class BlockEnd
{
    Jump,
    Branch,
    ForLoop,
    Return
};

struct JumpBlock
{
    StatementList Statements;

    BlockEnd End = BlockEnd::Jump;
    std::string Condition;
    unsigned Target = None;
    unsigned Next = None;
    Statement Loop;

    bool StartsLoopBody = false;
    std::vector<unsigned> FirstNodes;
};

struct JumpGraph
{
    std::vector<JumpBlock> Blocks;

    EdgeList FindEdges() const;
};

JumpGraph ReadJumpGraph(FunctionState &Function);
}
