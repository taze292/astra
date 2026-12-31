#include "LoopAnalysis.hpp"

#include "RegisterUse.hpp"
#include "SourceText.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned MaxJumpSteps = 64;

constexpr unsigned HiddenRegisters = 3;

// Searching in the code

template <typename List> unsigned FindInRange(const List &Registers, unsigned First, unsigned Count)
{
    for (unsigned Register : Registers)
        if (Register >= First && Register < First + Count)
            return Register;
    return None;
}

unsigned FindLiveRegister(const FunctionState &Function, unsigned Node, unsigned First, unsigned Count)
{
    for (unsigned Register = First; Register < First + Count; ++Register)
        if (Function.Flow.LiveIn[Node].test(Register))
            return Register;
    return None;
}

std::vector<unsigned> FindLoopJumps(const FunctionState &Function, unsigned Head)
{
    std::vector<unsigned> Jumps;
    for (unsigned Node : Function.Flow.Predecessors[Head])
    {
        Opcode Op = Function.Proto.Instructions[Node].Op;
        if (Node >= Head && Function.Flow.Dominates(Head, Node) && (IsJump(Op) || IsConditionalJump(Op)))
            Jumps.push_back(Node);
    }
    return Jumps;
}

unsigned FindWhileLoopEnd(const FunctionState &Function, unsigned Head, std::vector<unsigned> LoopJumps,
                          std::vector<unsigned> &SeenFor)
{
    const auto &Flow = Function.Flow;
    std::vector<unsigned> Pending = std::move(LoopJumps);
    unsigned End = Head + 1;
    SeenFor[Head] = Head;
    while (!Pending.empty())
    {
        unsigned Node = Pending.back();
        Pending.pop_back();
        if (SeenFor[Node] == Head)
            continue;
        SeenFor[Node] = Head;
        if (!Flow.IsReachable(Node))
            continue;
        if (!Flow.Dominates(Head, Node))
            throw StructureError("irreducible loop has an external entry");
        End = std::max(End, Node + 1);
        Function.Program.Budget.Spend(1 + Flow.Predecessors[Node].size());
        Pending.insert(Pending.end(), Flow.Predecessors[Node].begin(), Flow.Predecessors[Node].end());
    }
    return End;
}

// Values that are set before a loop

struct LoopDefaults
{
    std::vector<unsigned> Nodes;
    RegisterSet Registers;
    std::set<unsigned> Copied;
};

std::optional<LoopDefaults> FindDefaults(const FunctionState &Function, const LoopNodes &Loop, unsigned Exit)
{
    const auto &Instructions = Function.Proto.Instructions;
    const auto &Head = Instructions[Loop.Head];
    unsigned OwnRegisters = 0;
    if (Loop.IsForLoop)
        OwnRegisters = HiddenRegisters;
    if (IsGenericForPrepare(Head.Op) && Loop.IsForLoop)
        OwnRegisters += LoopVariableCount(Instructions[Loop.Tail]);
    auto BelongsToLoop = [&](unsigned Register)
    {
        return Register >= Head.A && Register < Head.A + OwnRegisters;
    };
    const auto &NeededInLoop = Function.Flow.LiveIn[Loop.IsForLoop ? Loop.Head + 1 : Loop.Head];

    LoopDefaults Defaults;
    unsigned Node = Loop.Tail + 1;
    while (Node != Exit)
    {
        Function.Program.Budget.Spend();
        const auto &Instr = Instructions[Node];
        if (IsJump(Instr.Op))
        {
            unsigned Next = Function.NodeAt(unsigned(Instr.JumpTarget()));
            if (Next <= Node || Next > Exit)
                return std::nullopt;
            Node = Next;
            continue;
        }

        if (Instr.Op == Opcode::Move)
        {
            unsigned Source = Function.ReadSymbol(Instr.B, Instr.Pc);
            if (!Function.IsStable(Source) || Source != Function.Symbols.Before(Loop.Head, Instr.B) ||
                BelongsToLoop(Instr.B))
                return std::nullopt;
            Defaults.Copied.insert(Source);
        }
        else if (!LoadedLiteral(Instr, Function.Proto, Function.Settings))
            return std::nullopt;

        if (Function.IsSharedOrBoxed(Instr.A) || NeededInLoop.test(Instr.A) || BelongsToLoop(Instr.A))
            return std::nullopt;
        Defaults.Registers.set(Instr.A);
        Defaults.Nodes.push_back(Node);
        ++Node;
        if (Node > Exit)
            return std::nullopt;
    }
    return Defaults;
}

bool CanLoopChange(const FunctionState &Function, const LoopNodes &Loop, const LoopDefaults &Defaults)
{
    const auto &Flow = Function.Flow;
    std::vector<unsigned> Pending;
    if (Loop.IsForLoop)
        Pending.push_back(Loop.Tail);
    else
    {
        const auto Sources = Flow.Predecessors[Loop.Head];
        Pending.assign(Sources.begin(), Sources.end());
    }

    std::vector<bool> IsSeen(Loop.Tail - Loop.Head + 1);
    while (!Pending.empty())
    {
        unsigned Node = Pending.back();
        Pending.pop_back();
        bool IsInside = Node >= Loop.Head && Node <= Loop.Tail && !(Loop.IsForLoop && Node == Loop.Head);
        if (!IsInside || IsSeen[Node - Loop.Head])
            continue;
        IsSeen[Node - Loop.Head] = true;
        Function.Program.Budget.Spend(1 + Flow.Predecessors[Node].size());

        bool IsLoopItself = Loop.IsForLoop && Node == Loop.Tail;
        for (unsigned Register : WrittenRegisters(Function.Proto.Instructions[Node], Function.Proto))
        {
            if (!IsLoopItself && Defaults.Registers.test(Register))
                return true;
            if (Defaults.Copied.contains(Function.Symbols.After(Node, Register)))
                return true;
        }
        if (Node != Loop.Head)
            Pending.insert(Pending.end(), Flow.Predecessors[Node].begin(), Flow.Predecessors[Node].end());
    }
    return false;
}
}

// Jumps out of a loop

unsigned FollowJumps(const FunctionState &Function, unsigned Pc)
{
    for (unsigned Step = 0; Step < MaxJumpSteps && Pc < Function.Proto.Code.size(); ++Step)
    {
        const auto &Instr = Function.Proto.Instructions[Function.NodeAt(Pc)];
        if (!IsJump(Instr.Op) || Instr.JumpTarget() == int(Pc))
            break;
        Function.Program.Budget.Spend();
        Pc = unsigned(Instr.JumpTarget());
    }
    return Pc;
}

bool IsSameExit(const FunctionState &Function, unsigned LeftPc, unsigned RightPc)
{
    LeftPc = FollowJumps(Function, LeftPc);
    RightPc = FollowJumps(Function, RightPc);
    if (LeftPc == RightPc)
        return true;
    if (LeftPc >= Function.Proto.Code.size() || RightPc >= Function.Proto.Code.size())
        return false;
    const auto &Left = Function.Proto.Instructions[Function.NodeAt(LeftPc)];
    const auto &Right = Function.Proto.Instructions[Function.NodeAt(RightPc)];
    return Left.Op == Opcode::Return && Right.Op == Opcode::Return && Left.A == Right.A && Left.B == Right.B;
}

unsigned FindLoopTail(const FunctionState &Function, const Instruction &Prepare)
{
    const auto &Instructions = Function.Proto.Instructions;
    Opcode TailOp = Prepare.Op == Opcode::NumericForPrepare ? Opcode::NumericForLoop : Opcode::GenericForLoop;
    unsigned Tail = None;
    for (unsigned Node : Function.Flow.Predecessors[Function.NodeAt(Prepare.NextPc)])
    {
        Function.Program.Budget.Spend();
        const auto &Instr = Instructions[Node];
        bool IsTail = Instr.Op == TailOp && Instr.A == Prepare.A && Instr.JumpTarget() == int(Prepare.NextPc);
        if (IsTail)
            Tail = Tail == None ? Node : std::max(Tail, Node);
    }
    return Tail == None ? unsigned(Instructions.size()) : Tail;
}

// Finding the loops

LoopRanges FindLoops(const FunctionState &Function)
{
    const auto &Instructions = Function.Proto.Instructions;
    const auto Count = unsigned(Instructions.size());
    LoopRanges Ranges;
    Ranges.WhileLoops.resize(Count);
    Ranges.AllLoops.resize(Count);

    std::vector<unsigned> SeenFor(Count, None);
    for (unsigned Head = 0; Head < Count; ++Head)
    {
        const auto &Instr = Instructions[Head];
        if (Instr.Op == Opcode::NumericForPrepare || IsGenericForPrepare(Instr.Op))
        {
            unsigned Tail = FindLoopTail(Function, Instr);
            if (Tail < Count)
                Ranges.AllLoops[Head] = Tail + 1;
        }
        auto LoopJumps = FindLoopJumps(Function, Head);
        if (LoopJumps.empty())
            continue;
        Ranges.WhileLoops[Head] = FindWhileLoopEnd(Function, Head, std::move(LoopJumps), SeenFor);
        Ranges.AllLoops[Head] = std::max(Ranges.AllLoops[Head], Ranges.WhileLoops[Head]);
    }
    return Ranges;
}

// Numeric and generic for loops

unsigned LoopVariableCount(const Instruction &Tail)
{
    return Tail.Aux & 255;
}

std::string LoopVariableName(unsigned Index)
{
    if (Index == 0)
        return "Key";
    if (Index == 1)
        return "Value";
    return "Item" + std::to_string(Index + 1);
}

void CheckNumericLoop(const FunctionState &Function, unsigned Head, unsigned Tail)
{
    const auto &Flow = Function.Flow;
    const auto &Instructions = Function.Proto.Instructions;
    const auto &Prepare = Instructions[Head];
    const auto &TailInstr = Instructions[Tail];
    if (!IsSameExit(Function, TailInstr.NextPc, unsigned(Prepare.JumpTarget())))
        throw StructureError("noncanonical numeric loop");
    if (FindLiveRegister(Function, Tail + 1, Prepare.A, HiddenRegisters) != None)
        throw StructureError("numeric loop exposes its hidden state");

    for (unsigned Node = Head + 1; Node < Tail; ++Node)
    {
        Function.Program.Budget.Spend(1 + Flow.Predecessors[Node].size());
        for (unsigned Before : Flow.Predecessors[Node])
            if (Flow.IsReachable(Before) && (Before < Head || Before > Tail))
                throw StructureError("numeric loop has an external entry");
        for (unsigned Next : Flow.Successors[Node])
            if ((Next <= Head || Next > Tail) && FindLiveRegister(Function, Next, Prepare.A, HiddenRegisters) != None)
                throw StructureError("numeric loop exposes hidden state on an exit");

        const auto &Instr = Instructions[Node];
        bool IsRepeatedTail = Instr.Op == Opcode::NumericForLoop && Instr.A == TailInstr.A &&
                              Instr.JumpTarget() == TailInstr.JumpTarget() &&
                              IsSameExit(Function, Instr.NextPc, TailInstr.NextPc);
        if (IsRepeatedTail)
            continue;
        if (Instr.Op != Opcode::CloseUpvalues &&
            FindInRange(ReadRegisters(Instr, Function.Proto), Prepare.A, HiddenRegisters - 1) != None)
            throw StructureError("numeric loop reads its hidden control state");
        if (FindInRange(WrittenRegisters(Instr, Function.Proto), Prepare.A, HiddenRegisters) != None)
            throw StructureError("numeric loop modifies its hidden control state");
    }
}

std::string FindGenericLoopProblem(const FunctionState &Function, unsigned Head, unsigned Tail, bool AllowRepeatedTails)
{
    const auto &Flow = Function.Flow;
    const auto &Instructions = Function.Proto.Instructions;
    const auto &Prepare = Instructions[Head];
    const auto &TailInstr = Instructions[Tail];
    if (Tail <= Head || TailInstr.Op != Opcode::GenericForLoop || TailInstr.A != Prepare.A ||
        TailInstr.JumpTarget() != int(Prepare.NextPc))
        return "noncanonical preparation/tail";

    unsigned Live = FindLiveRegister(Function, Tail + 1, Prepare.A, HiddenRegisters + LoopVariableCount(TailInstr));
    if (Live != None)
        return "register " + std::to_string(Live) + " live after loop at " + std::to_string(TailInstr.NextPc);

    for (unsigned Node = Head + 1; Node <= Tail; ++Node)
    {
        const auto &Instr = Instructions[Node];
        const std::string Place = std::to_string(Instr.Pc);
        Function.Program.Budget.Spend(1 + Flow.Predecessors[Node].size() + Flow.Successors[Node].size());
        for (unsigned Before : Flow.Predecessors[Node])
            if (Before < Head || Before > Tail)
                return "outside entry at " + Place;
        for (unsigned Next : Flow.Successors[Node])
            if (Next <= Head || Next > Tail)
                if (Live = FindLiveRegister(Function, Next, Prepare.A, HiddenRegisters); Live != None)
                    return "hidden register " + std::to_string(Live) + " live on exit at " + Place;
        if (Node == Tail)
            break;

        bool IsRepeatedTail = AllowRepeatedTails && Instr.Op == Opcode::GenericForLoop && Instr.A == TailInstr.A &&
                              Instr.JumpTarget() == TailInstr.JumpTarget() && Instr.Aux == TailInstr.Aux &&
                              FollowJumps(Function, Instr.NextPc) == FollowJumps(Function, TailInstr.NextPc);
        if (IsRepeatedTail)
            continue;
        unsigned Hidden = None;
        if (Instr.Op != Opcode::CloseUpvalues)
            Hidden = FindInRange(ReadRegisters(Instr, Function.Proto), Prepare.A, HiddenRegisters);
        if (Hidden != None)
            return "hidden register " + std::to_string(Hidden) + " read at " + Place;
        Hidden = FindInRange(WrittenRegisters(Instr, Function.Proto), Prepare.A, HiddenRegisters);
        if (Hidden != None)
            return "hidden register " + std::to_string(Hidden) + " written at " + Place;
    }
    return {};
}

// The code after a loop

unsigned FindLoopExit(const FunctionState &Function, const LoopNodes &Loop)
{
    const unsigned Finish = Loop.Tail + 1;
    unsigned Exit = Finish;
    for (unsigned Node = Loop.IsForLoop ? Loop.Head + 1 : Loop.Head; Node < Loop.Tail; ++Node)
    {
        Function.Program.Budget.Spend();
        const auto &Instr = Function.Proto.Instructions[Node];
        if ((!IsJump(Instr.Op) && !IsConditionalJump(Instr.Op)) || !Function.Flow.IsReachable(Node))
            continue;
        unsigned Target = Function.NodeAt(unsigned(Instr.JumpTarget()));
        if (Target <= Finish)
            continue;
        if (Exit != Finish && Exit != Target)
            return Finish;
        Exit = Target;
    }
    return Exit;
}

std::optional<std::vector<unsigned>> FindMovableDefaults(const FunctionState &Function, const LoopNodes &Loop,
                                                         unsigned Exit)
{
    auto Defaults = FindDefaults(Function, Loop, Exit);
    if (!Defaults || CanLoopChange(Function, Loop, *Defaults))
        return std::nullopt;
    return std::move(Defaults->Nodes);
}
}
