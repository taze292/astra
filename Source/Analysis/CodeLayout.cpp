#include "CodeLayout.hpp"

#include "BlockOrder.hpp"
#include "CodeBlocks.hpp"
#include "KnownBranches.hpp"
#include "SameBlocks.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned None = CodeBlock::None;

// Finding functions with an unusual layout

bool IsLoopTail(const Instruction &Instr)
{
    return Instr.Op == Opcode::NumericForLoop || Instr.Op == Opcode::GenericForLoop;
}

bool HasMisplacedBody(const Prototype &Proto, const Instruction &Tail)
{
    const unsigned BodyPc = unsigned(Tail.JumpTarget());
    auto Start = unsigned(Proto.InstructionAt(BodyPc));
    auto LeadsToBody = [&](const Instruction &Instr)
    {
        return IsJump(Instr.Op) && unsigned(Instr.JumpTarget()) == BodyPc;
    };
    while (Start > 0 && LeadsToBody(Proto.Instructions[Start - 1]))
        --Start;
    if (Start == 0)
        return true;
    const auto &Prepare = Proto.Instructions[Start - 1];
    const bool IsPrepare =
        Tail.Op == Opcode::NumericForLoop ? Prepare.Op == Opcode::NumericForPrepare : IsGenericForPrepare(Prepare.Op);
    return !IsPrepare || Prepare.A != Tail.A;
}

bool HasMisplacedLoop(const Prototype &Proto)
{
    return std::ranges::any_of(Proto.Instructions, [&](const Instruction &Instr)
                               { return IsLoopTail(Instr) && HasMisplacedBody(Proto, Instr); });
}

bool RunsMisplacedLoop(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, const std::vector<int> &Dominators)
{
    for (unsigned Index = 0; Index < Blocks.size(); ++Index)
    {
        if (Dominators[Index] < 0 || Blocks[Index].IsEmpty())
            continue;
        const auto &Last = Proto.Instructions[Blocks[Index].End - 1];
        if (IsLoopTail(Last) && HasMisplacedBody(Proto, Last))
            return true;
    }
    return false;
}

bool HasBackwardJump(const Prototype &Proto)
{
    return std::ranges::any_of(Proto.Instructions,
                               [&](const Instruction &Instr)
                               {
                                   const int Target = Instr.JumpTarget();
                                   return Target >= 0 && Target <= int(Instr.Pc) && !IsLoopTail(Instr);
                               });
}

// Compiled loops never start before the arguments are ready

bool RepeatsStart(const Prototype &Proto, const EdgeList &Edges, const std::vector<int> &Dominators)
{
    if (Proto.Instructions.front().Op != Opcode::PrepareVarargs)
        return false;
    for (unsigned Node = 0; Node < Edges.size(); ++Node)
        if (Dominators[Node] >= 0 && std::ranges::find(Edges[Node], 0u) != Edges[Node].end())
            return true;
    return false;
}

bool HasUnusualLayout(const EdgeList &Edges, const std::vector<int> &Dominators)
{
    auto Dominates = [&](unsigned First, unsigned Node)
    {
        while (Node > First)
            Node = unsigned(Dominators[Node]);
        return Node == First;
    };
    for (unsigned Node = 0; Node < Edges.size(); ++Node)
    {
        if (Dominators[Node] < 0)
            continue;
        if (Dominators[Node] > int(Node))
            return true;
    }
    for (unsigned Node = 0; Node < Edges.size(); ++Node)
        for (unsigned Next : Edges[Node])
            if (Dominators[Node] >= 0 && Next <= Node && !Dominates(Next, Node))
                return true;
    return false;
}

}

bool IsComplete(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, const std::vector<int> &Dominators)
{
    for (unsigned Index = 0; Index < Blocks.size(); ++Index)
    {
        const auto &Block = Blocks[Index];
        if (Dominators[Index] < 0)
            continue;
        const auto *Last = Block.IsEmpty() ? nullptr : &Proto.Instructions[Block.End - 1];
        const bool HasNoNext = Last && (Last->Op == Opcode::Return || IsGenericForPrepare(Last->Op));
        if (Block.Next == None && !HasNoNext)
            return false;
        if (Last && Last->Op == Opcode::ComparePrototype)
            return false;
    }
    return true;
}

// Writing the code in its new order

namespace
{
class LayoutWriter
{
public:
    LayoutWriter(Prototype &Proto, std::vector<CodeBlock> &Blocks, const std::vector<unsigned> &Order)
        : Proto(Proto), Blocks(Blocks), Order(Order), StartPcs(Blocks.size()), NewPcs(Proto.Code.size() + 1, None)
    {
    }

    void Write()
    {
        for (std::size_t Position = 0; Position < Order.size(); ++Position)
            WriteBlock(Position);
        for (auto [Node, Block] : Jumps)
            Instructions[Node].D = int(StartPcs[Block]) - int(Instructions[Node].Pc) - 1;
        MoveDebugLocals();

        Proto.Instructions = std::move(Instructions);
        Proto.Code.assign(NextPc, 0);
        Proto.Lines.clear();
        Proto.PcToInstruction.assign(NextPc, -1);
        for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
            Proto.PcToInstruction[Proto.Instructions[Node].Pc] = int(Node);
    }

private:
    Prototype &Proto;
    std::vector<CodeBlock> &Blocks;
    const std::vector<unsigned> &Order;

    std::vector<Instruction> Instructions;
    std::vector<std::pair<unsigned, unsigned>> Jumps;
    std::vector<unsigned> StartPcs;
    std::vector<unsigned> NewPcs;
    std::vector<unsigned> OldPcs;
    unsigned NextPc = 0;

    unsigned BlockAfter(std::size_t Position) const
    {
        return Position < Order.size() ? Order[Position] : None;
    }

    void Add(Instruction Instr, unsigned OldPc)
    {
        const unsigned Words = Instr.NextPc - Instr.Pc;
        Instr.Pc = NextPc;
        NextPc += Words;
        Instr.NextPc = NextPc;
        if (OldPc != None)
            NewPcs[OldPc] = Instr.Pc;
        OldPcs.push_back(OldPc);
        Instructions.push_back(std::move(Instr));
    }

    void AddJump(unsigned Block)
    {
        Jumps.emplace_back(unsigned(Instructions.size()), Block);
        Instruction Jump;
        Jump.Op = Opcode::Jump;
        Jump.NextPc = 1;
        Add(std::move(Jump), None);
    }

    bool IsSkippedLiteral(unsigned Block, unsigned Skipped, unsigned Following) const
    {
        if (Skipped == None || Following == None || Blocks[Block].Next != Following ||
            Blocks[Skipped].Next != Following || Blocks[Skipped].End != Blocks[Skipped].First + 1)
            return false;
        const auto &First = Proto.Instructions[Blocks[Block].End - 1];
        const auto &Second = Proto.Instructions[Blocks[Skipped].First];
        return First.Op == Opcode::LoadBoolean && Second.Op == Opcode::LoadBoolean && First.A == Second.A;
    }

    void WriteBlock(std::size_t Position)
    {
        const unsigned Index = Order[Position];
        const unsigned Following = BlockAfter(Position + 1);
        auto &Block = Blocks[Index];
        StartPcs[Index] = NextPc;
        for (unsigned Node = Block.First; Node < Block.End; ++Node)
        {
            auto Instr = Proto.Instructions[Node];
            if (Instr.Op == Opcode::LoadBoolean)
                Instr.C = 0;
            Add(std::move(Instr), Proto.Instructions[Node].Pc);
        }
        if (Block.IsEmpty() && Block.Next == Following && Following != None)
            return;

        if (Block.Target != None)
        {
            auto &Last = Instructions.back();
            const bool CanInvert = IsConditionalJump(Last.Op) && Block.Target == Following && Block.Next != Following;
            if (CanInvert)
            {
                if (OppositeJump(Last.Op) == Last.Op)
                    Last.Aux ^= 1u << 31;
                Last.Op = OppositeJump(Last.Op);
                std::swap(Block.Target, Block.Next);
            }
            Jumps.emplace_back(unsigned(Instructions.size()) - 1, Block.Target);
        }
        if (Block.Next == None || Block.Next == Following)
            return;
        if (!Block.IsEmpty() && IsSkippedLiteral(Index, Following, BlockAfter(Position + 2)))
            Instructions.back().C = 1;
        else
            AddJump(Block.Next);
    }

    void MoveDebugLocals()
    {
        std::vector<DebugLocal> Moved;
        for (auto &Local : Proto.Locals)
        {
            unsigned Start = Local.StartPc;
            while (Start < Local.EndPc && NewPcs[Start] == None)
                ++Start;
            if (Start >= Local.EndPc)
                continue;
            const unsigned NewStart = NewPcs[Start];
            auto Node = std::ranges::lower_bound(Instructions, NewStart, {}, &Instruction::Pc) - Instructions.begin();
            unsigned NewEnd = NewStart;
            for (; std::size_t(Node) < Instructions.size(); ++Node)
            {
                const unsigned OldPc = OldPcs[std::size_t(Node)];
                if (OldPc != None && (OldPc < Local.StartPc || OldPc >= Local.EndPc))
                    break;
                NewEnd = Instructions[std::size_t(Node)].NextPc;
            }
            Local.StartPc = Local.StartPc <= 1 && NewStart <= 1 ? Local.StartPc : NewStart;
            Local.EndPc = NewEnd;
            Moved.push_back(std::move(Local));
        }
        Proto.Locals = std::move(Moved);
    }
};

}

namespace
{
// The edges for the order leave out some jumps, so blocks could be missing

void AddMissingBlocks(const std::vector<CodeBlock> &Blocks, std::vector<unsigned> &Order)
{
    std::vector<bool> IsKnown(Blocks.size());
    for (unsigned Block : Order)
        IsKnown[Block] = true;
    for (std::size_t Position = 0; Position < Order.size(); ++Position)
        for (unsigned Next : {Blocks[Order[Position]].Target, Blocks[Order[Position]].Next})
            if (Next != None && !IsKnown[Next])
            {
                IsKnown[Next] = true;
                Order.push_back(Next);
            }
}
}

void WriteCodeLayout(Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget, bool KeepsOrder)
{
    SkipEmptyBlocks(Blocks);
    const auto Edges = FindBlockEdges(Proto, Blocks);
    const auto Dominators = FindDominators(Edges, ReverseEdges(Edges), 0, Budget);
    std::vector<unsigned> Order;
    if (!KeepsOrder)
        Order = BlockOrder(Edges, Dominators, Budget).Find();
    else
        for (unsigned Block = 0; Block < Blocks.size(); ++Block)
            if (Dominators[Block] >= 0)
                Order.push_back(Block);
    AddMissingBlocks(Blocks, Order);
    LayoutWriter(Proto, Blocks, Order).Write();
}

namespace
{
void RestoreFunction(Prototype &Proto, bool Simplifies, AnalysisBudget &Budget)
{
    if (!HasMisplacedLoop(Proto) && !HasBackwardJump(Proto))
        return;
    auto Blocks = FindCodeBlocks(Proto);
    const auto Edges = FindBlockEdges(Proto, Blocks);
    const auto Dominators = FindDominators(Edges, ReverseEdges(Edges), 0, Budget);
    if (!RunsMisplacedLoop(Proto, Blocks, Dominators) && !RepeatsStart(Proto, Edges, Dominators) &&
        !HasUnusualLayout(Edges, Dominators))
        return;
    if (!IsComplete(Proto, Blocks, Dominators))
        return;

    Proto.HasUnusualLayout = true;
    if (Simplifies)
        RemoveKnownBranches(Proto, Blocks, Budget);
    else
        SeparateDeadCode(Proto, Blocks, Budget);
    MergeSameBlocks(Proto, Blocks, Budget);
    WriteCodeLayout(Proto, Blocks, Budget);
}
}

void RestoreCodeLayout(Chunk &Parsed, std::size_t MaxWork, bool Simplifies)
{
    AnalysisBudget Budget{MaxWork};
    for (auto &Proto : Parsed.Prototypes)
        RestoreFunction(Proto, Simplifies, Budget);
}
}
