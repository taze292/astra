#include "CodeBlocks.hpp"

namespace Astra
{
namespace
{
unsigned TargetNode(const Prototype &Proto, const Instruction &Instr)
{
    return unsigned(Proto.InstructionAt(unsigned(Instr.JumpTarget())));
}

bool EndsBlock(const Instruction &Instr)
{
    return Instr.JumpTarget() >= 0 || Instr.Op == Opcode::Return;
}
}

// Splitting the code

std::vector<CodeBlock> FindCodeBlocks(const Prototype &Proto)
{
    const auto &Instructions = Proto.Instructions;
    const auto Count = unsigned(Instructions.size());
    std::vector<bool> StartsBlock(Count + 1);
    StartsBlock[0] = true;
    for (unsigned Node = 0; Node < Count; ++Node)
    {
        if (!EndsBlock(Instructions[Node]))
            continue;
        StartsBlock[Node + 1] = true;
        if (Instructions[Node].JumpTarget() >= 0)
            StartsBlock[TargetNode(Proto, Instructions[Node])] = true;
    }

    std::vector<unsigned> BlockAt(Count + 1, CodeBlock::None);
    std::vector<CodeBlock> Blocks;
    for (unsigned Node = 0; Node < Count; ++Node)
    {
        if (StartsBlock[Node])
            Blocks.push_back({Node, Node});
        Blocks.back().End = Node + 1;
        BlockAt[Node] = unsigned(Blocks.size()) - 1;
    }

    for (auto &Block : Blocks)
    {
        const auto &Last = Instructions[Block.End - 1];
        if (Last.Op == Opcode::Return)
            continue;
        const unsigned Target = Last.JumpTarget() < 0 ? CodeBlock::None : BlockAt[TargetNode(Proto, Last)];
        if (IsJump(Last.Op) || Last.Op == Opcode::LoadBoolean)
        {
            Block.Next = Target == CodeBlock::None ? BlockAt[Block.End] : Target;
            if (IsJump(Last.Op))
                --Block.End;
            continue;
        }
        Block.Target = Target;
        if (!IsGenericForPrepare(Last.Op))
            Block.Next = BlockAt[Block.End];
    }
    return Blocks;
}

void SkipEmptyBlocks(std::vector<CodeBlock> &Blocks)
{
    auto Skip = [&](unsigned Block)
    {
        for (std::size_t Step = 0; Step < Blocks.size() && Block != CodeBlock::None; ++Step)
        {
            if (!Blocks[Block].IsEmpty() || Blocks[Block].Next == Block)
                break;
            Block = Blocks[Block].Next;
        }
        return Block;
    };
    for (auto &Block : Blocks)
    {
        Block.Next = Skip(Block.Next);
        Block.Target = Skip(Block.Target);
    }
}

// Which block can follow which

namespace
{
std::vector<bool> FindReached(const EdgeList &Edges)
{
    std::vector<bool> IsReached(Edges.size());
    std::vector<unsigned> Pending{0};
    IsReached[0] = true;
    while (!Pending.empty())
    {
        const unsigned Block = Pending.back();
        Pending.pop_back();
        for (unsigned Target : Edges[Block])
            if (!IsReached[Target])
            {
                IsReached[Target] = true;
                Pending.push_back(Target);
            }
    }
    return IsReached;
}

bool EndsWithGenericPrepare(const Prototype &Proto, const CodeBlock &Block)
{
    return !Block.IsEmpty() && Block.Target != CodeBlock::None &&
           IsGenericForPrepare(Proto.Instructions[Block.End - 1].Op);
}

void PutBodiesBeforeTails(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, EdgeList &Edges)
{
    const auto IsReached = FindReached(Edges);
    std::vector<bool> HasOtherSource(Blocks.size());
    for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        if (IsReached[Index] && !EndsWithGenericPrepare(Proto, Blocks[Index]))
            for (unsigned Target : Edges[Index])
                HasOtherSource[Target] = true;
    for (unsigned Index = 0; Index < Blocks.size(); ++Index)
    {
        const unsigned Tail = Blocks[Index].Target;
        if (!EndsWithGenericPrepare(Proto, Blocks[Index]))
            continue;
        if (HasOtherSource[Tail] && Blocks[Tail].Target != Tail)
            std::erase(Edges[Index], Tail);
        else
            std::erase(Edges[Tail], Blocks[Tail].Target);
    }
}
}

EdgeList FindBlockEdges(const Prototype &Proto, const std::vector<CodeBlock> &Blocks)
{
    EdgeList Edges(Blocks.size());
    for (unsigned Index = 0; Index < Blocks.size(); ++Index)
    {
        const auto &Block = Blocks[Index];
        auto Add = [&](unsigned Target)
        {
            if (Target != CodeBlock::None)
                Edges[Index].push_back(Target);
        };
        if (EndsWithGenericPrepare(Proto, Block))
        {
            const auto &Tail = Blocks[Block.Target];
            Add(Tail.Next);
            Add(Block.Target);
            Add(Tail.Target);
            continue;
        }
        Add(Block.Target);
        Add(Block.Next);
    }
    PutBodiesBeforeTails(Proto, Blocks, Edges);
    return Edges;
}

// The jump that goes the other way

Opcode OppositeJump(Opcode Op)
{
    switch (Op)
    {
    case Opcode::JumpIf:
        return Opcode::JumpIfNot;
    case Opcode::JumpIfNot:
        return Opcode::JumpIf;
    case Opcode::JumpIfEqual:
        return Opcode::JumpIfNotEqual;
    case Opcode::JumpIfNotEqual:
        return Opcode::JumpIfEqual;
    case Opcode::JumpIfLess:
        return Opcode::JumpIfNotLess;
    case Opcode::JumpIfNotLess:
        return Opcode::JumpIfLess;
    case Opcode::JumpIfLessEqual:
        return Opcode::JumpIfNotLessEqual;
    case Opcode::JumpIfNotLessEqual:
        return Opcode::JumpIfLessEqual;
    default:
        return Op;
    }
}
}
