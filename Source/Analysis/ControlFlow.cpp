#include "ControlFlow.hpp"

#include "RegisterUse.hpp"

#include <algorithm>
#include <queue>
#include <utility>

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
    explicit WorkQueue(std::size_t NodeCount) : IsQueued(NodeCount, false) {}

    bool IsEmpty() const
    {
        return Nodes.empty();
    }

    void Add(unsigned Node)
    {
        if (IsQueued[Node])
            return;
        IsQueued[Node] = true;
        Nodes.push(Node);
    }

    unsigned Take()
    {
        unsigned Node = Nodes.front();
        Nodes.pop();
        IsQueued[Node] = false;
        return Node;
    }

private:
    std::queue<unsigned> Nodes;
    std::vector<bool> IsQueued;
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
    NumberDominatorTree();
    FindLiveRegisters(Proto, Budget);
}

void ControlFlow::FindEdgesAndBlocks(const Prototype &Proto)
{
    auto Count = unsigned(Proto.Instructions.size());
    Successors.resize(Count + 1);
    Predecessors.resize(Count + 1);
    std::vector<bool> StartsBlock(Count + 1);

    for (unsigned Node = 0; Node < Count; ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        auto AddEdge = [&](unsigned Target)
        {
            Successors[Node].push_back(Target);
            Predecessors[Target].push_back(Node);
        };

        if (Instr.JumpTarget() >= 0)
        {
            auto Target = unsigned(Proto.InstructionAt(unsigned(Instr.JumpTarget())));
            AddEdge(Target);
            StartsBlock[Target] = true;
            StartsBlock[Node + 1] = true;
        }

        if (Instr.Op == Opcode::Return)
            AddEdge(Count);
        else if (!EndsStraightLine(Instr))
            AddEdge(Node + 1);
        if (EndsStraightLine(Instr))
            StartsBlock[Node + 1] = true;
    }

    unsigned Block = 0;
    for (unsigned Node = 0; Node < Count; ++Node)
    {
        if (Node && StartsBlock[Node])
            ++Block;
        Blocks.push_back(Block);
    }
}

void ControlFlow::NumberDominatorTree()
{
    auto Count = unsigned(Dominators.size());
    auto IsRoot = [&](unsigned Node)
    {
        return Dominators[Node] < 0 || unsigned(Dominators[Node]) == Node;
    };

    EdgeList Children(Count);
    for (unsigned Node = 0; Node < Count; ++Node)
        if (!IsRoot(Node))
            Children[unsigned(Dominators[Node])].push_back(Node);

    EnterOrder.resize(Count);
    ExitOrder.resize(Count);
    unsigned Clock = 0;
    for (unsigned Root = 0; Root < Count; ++Root)
    {
        if (!IsRoot(Root))
            continue;

        std::vector<std::pair<unsigned, unsigned>> Stack{{Root, 0}};
        EnterOrder[Root] = Clock++;
        while (!Stack.empty())
        {
            auto &[Node, NextChild] = Stack.back();
            if (NextChild == Children[Node].size())
            {
                ExitOrder[Node] = Clock;
                Stack.pop_back();
                continue;
            }
            unsigned Child = Children[Node][NextChild++];
            EnterOrder[Child] = Clock++;
            Stack.emplace_back(Child, 0);
        }
    }
}

bool ControlFlow::Dominates(unsigned First, unsigned Node) const
{
    return EnterOrder[First] <= EnterOrder[Node] && EnterOrder[Node] < ExitOrder[First];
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
