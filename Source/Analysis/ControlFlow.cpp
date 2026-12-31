#include "ControlFlow.hpp"

#include "RegisterUse.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
bool EndsStraightLine(const Instruction &Instr)
{
    switch (Instr.Op)
    {
    case Opcode::Jump:
    case Opcode::JumpBack:
    case Opcode::JumpExtended:
    case Opcode::Return:
    case Opcode::GenericForPrepare:
    case Opcode::GenericForPrepareNext:
    case Opcode::GenericForPrepareInext:
        return true;
    case Opcode::LoadBoolean:
        return Instr.C != 0;
    default:
        return false;
    }
}

// Queue of blocks to visit

class WorkQueue
{
public:
    explicit WorkQueue(std::size_t NodeCount) : Nodes(NodeCount), IsQueued(NodeCount, false) {}

    bool IsEmpty() const
    {
        return Count == 0;
    }

    void Add(unsigned Node)
    {
        if (IsQueued[Node])
            return;
        IsQueued[Node] = true;
        Nodes[End] = Node;
        End = Next(End);
        ++Count;
    }

    unsigned Take()
    {
        const unsigned Node = Nodes[Start];
        Start = Next(Start);
        --Count;
        IsQueued[Node] = false;
        return Node;
    }

private:
    std::vector<unsigned> Nodes;
    std::vector<bool> IsQueued;
    std::size_t Start = 0;
    std::size_t End = 0;
    std::size_t Count = 0;

    std::size_t Next(std::size_t Place) const
    {
        return Place + 1 == Nodes.size() ? 0 : Place + 1;
    }
};
}

// Building the graph

ControlFlow::ControlFlow(const Prototype &Proto, std::size_t MaxCells, AnalysisBudget &Budget)
{
    auto Count = unsigned(Proto.Instructions.size());
    if (std::uint64_t(Count) * std::max(1u, Proto.StackSize) > MaxCells)
        throw Error("Function control-flow exceeds analysis limit");
    Budget.Spend(Count);

    FindEdgesAndBlocks(Proto);
    Dominators = FindDominators(Successors, Predecessors, 0, Budget);
    PostDominators = FindDominators(Predecessors, Successors, Count, Budget);
    Tree = DominatorTree(Dominators);
    FindLiveRegisters(Proto, Budget);
}

void ControlFlow::FindEdgesAndBlocks(const Prototype &Proto)
{
    auto Count = unsigned(Proto.Instructions.size());
    Successors.Starts.reserve(Count + std::size_t(2));
    Successors.Targets.reserve(Count + Count / 4);
    Blocks.reserve(Count);
    std::vector<bool> StartsBlock(Count + 1);

    for (unsigned Node = 0; Node < Count; ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (Instr.JumpTarget() >= 0)
        {
            auto Target = unsigned(Proto.InstructionAt(unsigned(Instr.JumpTarget())));
            Successors.Add(Target);
            StartsBlock[Target] = true;
            StartsBlock[Node + 1] = true;
        }

        if (Instr.Op == Opcode::Return)
            Successors.Add(Count);
        else if (!EndsStraightLine(Instr))
            Successors.Add(Node + 1);
        if (EndsStraightLine(Instr))
            StartsBlock[Node + 1] = true;
        Successors.FinishNode();
    }
    Successors.FinishNode();
    Predecessors = ReverseEdges(Successors);

    unsigned Block = 0;
    for (unsigned Node = 0; Node < Count; ++Node)
    {
        if (Node && StartsBlock[Node])
            ++Block;
        Blocks.push_back(Block);
    }
}

// Registers that are in use

std::vector<RegisterSet> ControlFlow::FindSharedRegisters(const Prototype &Proto, AnalysisBudget &Budget) const
{
    auto Count = unsigned(Proto.Instructions.size());
    std::vector<RegisterSet> Shared(Count);
    WorkQueue Queue(Count);
    for (unsigned Node = 0; Node < Count; ++Node)
        Queue.Add(Node);

    while (!Queue.IsEmpty())
    {
        unsigned Node = Queue.Take();
        const auto &Instr = Proto.Instructions[Node];

        RegisterSet After = Shared[Node];
        if (Instr.Op == Opcode::CloseUpvalues)
            for (unsigned Register = Instr.A; Register < Proto.StackSize; ++Register)
                After.reset(Register);
        for (const auto &Captured : Instr.Captures)
            if (Captured.Kind == CaptureKind::Reference)
                After.set(Captured.Index);

        Budget.Spend(1 + Successors[Node].size() + Instr.Captures.size());
        for (unsigned Next : Successors[Node])
        {
            if (Next >= Count || (Shared[Next] | After) == Shared[Next])
                continue;
            Shared[Next] |= After;
            Queue.Add(Next);
        }
    }
    return Shared;
}

void ControlFlow::FindLiveRegisters(const Prototype &Proto, AnalysisBudget &Budget)
{
    auto Count = unsigned(Proto.Instructions.size());
    LiveIn.resize(Count + 1);

    std::vector<RegisterSet> Used = FindSharedRegisters(Proto, Budget);
    std::vector<RegisterSet> Written(Count);
    WorkQueue Queue(Count);
    for (unsigned Node = 0; Node < Count; ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (Instr.Op == Opcode::CloseUpvalues)
        {
            for (unsigned Register = 0; Register < Instr.A; ++Register)
                Used[Node].reset(Register);
        }
        else
        {
            Used[Node].reset();
            for (unsigned Register : ReadRegisters(Instr, Proto))
                Used[Node].set(Register);
        }
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            Written[Node].set(Register);
    }

    for (unsigned Node = Count; Node-- > 0;)
        Queue.Add(Node);
    while (!Queue.IsEmpty())
    {
        unsigned Node = Queue.Take();
        Budget.Spend(1 + Successors[Node].size() + Predecessors[Node].size());

        RegisterSet LiveOut;
        for (unsigned Next : Successors[Node])
            LiveOut |= LiveIn[Next];
        RegisterSet Live = Used[Node] | (LiveOut & ~Written[Node]);
        if (Live == LiveIn[Node])
            continue;

        LiveIn[Node] = Live;
        for (unsigned Previous : Predecessors[Node])
            Queue.Add(Previous);
    }
}
}
