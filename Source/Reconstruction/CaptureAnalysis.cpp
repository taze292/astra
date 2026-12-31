#include "CaptureAnalysis.hpp"

#include "RegisterUse.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
template <typename List> bool Contains(const List &Registers, unsigned Register)
{
    return std::ranges::find(Registers, Register) != Registers.end();
}

bool CapturesReference(const Instruction &Instr, unsigned Register)
{
    return std::any_of(Instr.Captures.begin(), Instr.Captures.end(), [&](const Capture &Taken)
                       { return Taken.Kind == CaptureKind::Reference && Taken.Index == Register; });
}

bool ClosesRegister(const Instruction &Instr, unsigned Register)
{
    return Instr.Op == Opcode::CloseUpvalues && Register >= Instr.A;
}

bool HasNoSideEffect(Opcode Op)
{
    switch (Op)
    {
    case Opcode::Nop:
    case Opcode::CloseUpvalues:
    case Opcode::Return:
    case Opcode::Move:
    case Opcode::LoadNil:
    case Opcode::LoadBoolean:
    case Opcode::LoadNumber:
    case Opcode::LoadConstant:
    case Opcode::LoadConstantExtended:
    case Opcode::Jump:
    case Opcode::JumpBack:
    case Opcode::JumpIf:
    case Opcode::JumpIfNot:
        return true;
    default:
        return false;
    }
}

// Rounds of a loop

bool CanStartRound(const FunctionState &Function, unsigned From, unsigned To)
{
    return To <= From || Function.Proto.Instructions[To].Op == Opcode::GenericForLoop;
}

unsigned BodyStart(const FunctionState &Function, unsigned Header)
{
    const auto &Instr = Function.Proto.Instructions[Header];
    return Instr.Op == Opcode::GenericForLoop ? Function.NodeAt(unsigned(Instr.JumpTarget())) : Header;
}

// Places where captured variables start and end

struct CapturePlaces
{
    std::vector<unsigned> Nodes;
    std::vector<unsigned> Closes;
    std::vector<unsigned> BlockEnds;

    explicit CapturePlaces(const FunctionState &Function)
    {
        const auto &Instructions = Function.Proto.Instructions;
        const auto &Blocks = Function.Flow.Blocks;
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            const auto &Instr = Instructions[Node];
            const bool IsClose = Instr.Op == Opcode::CloseUpvalues;
            if (IsClose)
                Closes.push_back(Node);
            if (IsClose || !Instr.Captures.empty())
                Nodes.push_back(Node);
            if (Node + 1 == Instructions.size() || Blocks[Node + 1] != Blocks[Node])
                BlockEnds.push_back(Node + 1);
        }
    }
};

// Checking one register

class RegisterCheck
{
public:
    RegisterCheck(const FunctionState &Function, const CapturePlaces &Places, unsigned Register)
        : Function(Function), Instructions(Function.Proto.Instructions), Places(Places), Register(Register)
    {
    }

    std::vector<RepeatedCapture> RepeatedCaptures;

    bool CanBeLocal()
    {
        for (unsigned Node : Places.Nodes)
        {
            if (CapturesReference(Instructions[Node], Register) && !CheckCapture(Node))
                return false;
            if (ClosesRegister(Instructions[Node], Register) && !CheckClose(Node))
                return false;
        }
        return true;
    }

private:
    struct Edge
    {
        unsigned From;
        unsigned To;
    };

    const FunctionState &Function;
    const std::vector<Instruction> &Instructions;
    const CapturePlaces &Places;
    const unsigned Register;

    unsigned FindClose(unsigned Node, unsigned End) const
    {
        auto Next = std::ranges::lower_bound(Places.Closes, Node);
        while (Next != Places.Closes.end() && *Next < End && !ClosesRegister(Instructions[*Next], Register))
            ++Next;
        return Next == Places.Closes.end() ? End : std::min(*Next, End);
    }

    bool IsReachedAgain(unsigned Start) const
    {
        const auto &Blocks = Function.Flow.Blocks;
        std::vector<bool> IsSeen(Places.BlockEnds.size());
        std::vector<unsigned> Pending;
        std::size_t SeenNodes = 0;
        bool IsAgain = false;
        auto Follow = [&](unsigned Node, unsigned End)
        {
            const unsigned Close = FindClose(Node, End);
            SeenNodes += Close - Node + (Close < End ? 1 : 0);
            if (Close == End)
                for (unsigned Next : Function.Flow.Successors[End - 1])
                    if (Next < Instructions.size())
                        Pending.push_back(Next);
        };
        if (Start + 1 == Places.BlockEnds[Blocks[Start]])
            for (unsigned Next : Function.Flow.Successors[Start])
            {
                if (Next < Instructions.size())
                    Pending.push_back(Next);
            }
        else
            Follow(Start + 1, Places.BlockEnds[Blocks[Start]]);
        while (!Pending.empty())
        {
            const unsigned Node = Pending.back();
            Pending.pop_back();
            const unsigned Block = Blocks[Node];
            if (IsSeen[Block])
                continue;
            IsSeen[Block] = true;
            if (Block != Blocks[Start])
            {
                Follow(Node, Places.BlockEnds[Block]);
                continue;
            }
            const unsigned Close = FindClose(Node, Start + 1);
            IsAgain = Close > Start;
            SeenNodes += std::min(Close, Start) - Node + 1;
        }
        Function.Program.Budget.Spend(SeenNodes);
        return IsAgain;
    }

    bool CheckCapture(unsigned Start)
    {
        if (!IsReachedAgain(Start))
            return true;

        std::vector<bool> IsSeen(Instructions.size());
        const auto First = Function.Flow.Successors[Start];
        std::vector<unsigned> Pending(First.begin(), First.end());
        std::vector<Edge> Jumps;
        bool IsWritten = false;
        while (!Pending.empty())
        {
            unsigned Node = Pending.back();
            Pending.pop_back();
            if (Node >= Instructions.size() || IsSeen[Node])
                continue;
            IsSeen[Node] = true;

            const auto &Instr = Instructions[Node];
            if (ClosesRegister(Instr, Register))
                continue;
            IsWritten |= Contains(WrittenRegisters(Instr, Function.Proto), Register);
            for (unsigned Next : Function.Flow.Successors[Node])
            {
                Pending.push_back(Next);
                if (Next < Instructions.size() && CanStartRound(Function, Node, Next))
                    Jumps.push_back({Node, Next});
            }
        }
        if (!IsWritten)
            return true;

        Function.Program.Budget.Spend(Jumps.size());
        std::set<unsigned> LoopStarts;
        for (const auto &Jump : Jumps)
            if (IsSeen[Jump.To] && Function.Flow.Dominates(Jump.To, Jump.From) &&
                Function.Flow.Dominates(Jump.To, Start))
                LoopStarts.insert(BodyStart(Function, Jump.To));
        RepeatedCaptures.push_back({Start, Register, {LoopStarts.begin(), LoopStarts.end()}});
        return !LoopStarts.empty();
    }

    bool CheckClose(unsigned Start)
    {
        std::vector<bool> IsSeen(Instructions.size());
        const auto First = Function.Flow.Successors[Start];
        std::vector<unsigned> Pending(First.begin(), First.end());
        bool IsOldValueRead = false;
        bool HasSideEffect = false;
        while (!Pending.empty())
        {
            unsigned Node = Pending.back();
            Pending.pop_back();
            if (Node >= Instructions.size() || IsSeen[Node])
                continue;
            IsSeen[Node] = true;
            Function.Program.Budget.Spend();

            const auto &Instr = Instructions[Node];
            bool IsRead = Instr.Op != Opcode::CloseUpvalues && Contains(ReadRegisters(Instr, Function.Proto), Register);
            bool IsWritten = Contains(WrittenRegisters(Instr, Function.Proto), Register);
            if (IsWritten && !IsRead)
                continue;

            IsOldValueRead |= IsRead;
            HasSideEffect |= !HasNoSideEffect(Instr.Op);
            if (IsWritten || (IsOldValueRead && HasSideEffect))
                return false;
            const auto &Next = Function.Flow.Successors[Node];
            Pending.insert(Pending.end(), Next.begin(), Next.end());
        }
        return true;
    }
};
}

// Checking the whole function

CaptureAnalysis AnalyzeCaptures(const FunctionState &Function)
{
    CaptureAnalysis Result;
    for (const auto &Instr : Function.Proto.Instructions)
        for (const auto &Taken : Instr.Captures)
            if (Taken.Kind == CaptureKind::Reference)
                Result.BoxedRegisters.insert(Taken.Index);
    if (!Function.Settings.NativeCaptures || Function.Settings.ForceStateMachine)
        return Result;

    if (Result.BoxedRegisters.empty())
        return Result;

    const CapturePlaces Places(Function);
    for (unsigned Register : std::set<unsigned>(Result.BoxedRegisters))
    {
        RegisterCheck Check(Function, Places, Register);
        if (!Check.CanBeLocal())
            continue;
        Result.BoxedRegisters.erase(Register);
        Result.SharedRegisters.insert(Register);
        Result.RepeatedCaptures.insert(Result.RepeatedCaptures.end(), Check.RepeatedCaptures.begin(),
                                       Check.RepeatedCaptures.end());
    }
    return Result;
}

// Variables that are used again after they were closed

namespace
{
bool IsWrittenAfterClose(const FunctionState &Function, unsigned Close, unsigned Register)
{
    const auto &Instructions = Function.Proto.Instructions;
    const unsigned SymbolId = Function.Symbols.Before(Close, Register);
    if (!Function.Program.Symbols[SymbolId].IsShared)
        return false;

    std::vector<bool> IsSeen(Instructions.size());
    std::vector<unsigned> Pending{Close};
    while (!Pending.empty())
    {
        const unsigned Node = Pending.back();
        Pending.pop_back();
        Function.Program.Budget.Spend();
        if (Contains(WrittenRegisters(Instructions[Node], Function.Proto), Register))
        {
            if (Function.Symbols.After(Node, Register) == SymbolId)
                return true;
            continue;
        }
        for (unsigned Next : Function.Flow.Successors[Node])
        {
            if (Next >= Instructions.size() || IsSeen[Next])
                continue;
            const bool StartsNewRound = Function.Flow.Dominates(Next, Node);
            if (StartsNewRound &&
                !Contains(Function.OuterVariablesOf(Function.PcOf(BodyStart(Function, Next))), SymbolId))
                continue;
            IsSeen[Next] = true;
            Pending.push_back(Next);
        }
    }
    return false;
}
}

bool HasReusedCaptures(const FunctionState &Function)
{
    if (Function.SharedRegisters.empty())
        return false;
    for (unsigned Node = 0; Node < Function.Proto.Instructions.size(); ++Node)
    {
        if (Function.Proto.Instructions[Node].Op != Opcode::CloseUpvalues || !Function.Flow.IsReachable(Node))
            continue;
        for (unsigned Register : Function.SharedRegisters)
            if (ClosesRegister(Function.Proto.Instructions[Node], Register) &&
                IsWrittenAfterClose(Function, Node, Register))
                return true;
    }
    return false;
}
}
