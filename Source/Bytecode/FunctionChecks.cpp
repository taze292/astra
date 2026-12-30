#include "CodeChecks.hpp"
#include "RegisterUse.hpp"

#include <optional>

namespace Astra
{
namespace
{
constexpr unsigned NoRegister = ~0u;

RegisterSet RegistersFrom(unsigned First)
{
    return ~RegisterSet{} << First;
}

bool HasOpenArguments(const Instruction &Instr)
{
    switch (Instr.Op)
    {
    case Opcode::Call:
    case Opcode::CallFeedback:
    case Opcode::Return:
        return Instr.B == 0;
    case Opcode::SetList:
        return Instr.C == 0;
    default:
        return false;
    }
}

bool HasOpenResults(const Instruction &Instr)
{
    return (IsCall(Instr.Op) && Instr.C == 0) || (Instr.Op == Opcode::GetVarargs && Instr.B == 0);
}

class FunctionChecker
{
public:
    FunctionChecker(Chunk &Parsed, unsigned PrototypeId)
        : Parsed(Parsed), Proto(Parsed.Prototypes[PrototypeId]), Instructions(Proto.Instructions)
    {
    }

    void Check()
    {
        CheckStartAndEnd();
        FindJumpTargets();
        CheckLoops();
        CheckOpenValues();
        CheckNeighbors();
        CheckChildren();
        CheckChangedUpvalues();
        CheckVariables(Parsed, Proto);
        CheckFeedback();
        CheckStackSize();
        CheckConstants(Proto);
        CheckTables(Parsed, Proto);
        CheckRegisterValues();
    }

private:
    struct State
    {
        RegisterSet Filled;
        RegisterSet Captured;

        bool operator==(const State &) const = default;
    };

    Chunk &Parsed;
    Prototype &Proto;
    const std::vector<Instruction> &Instructions;
    std::vector<int> JumpTargets;
    std::vector<bool> IsJumpTarget;

    std::vector<unsigned> StateNumbers;
    std::vector<std::optional<State>> States;
    std::vector<bool> IsWaiting;

    [[noreturn]] void Fail(const Instruction &Instr, const std::string &Message) const
    {
        throw Error(OpcodeName(Instr.Op) + " at PC " + std::to_string(Instr.Pc) + ": " + Message);
    }

    // Start, end, and jumps

    void CheckStartAndEnd() const
    {
        const Instruction &First = Instructions.front();
        if (Proto.IsVararg != (First.Op == Opcode::PrepareVarargs))
            Fail(First, "a function has PREPVARARGS at its start only if it has variable arguments");
        if (Proto.IsVararg && First.A != Proto.ParameterCount)
            Fail(First, "wrong number of parameters");
        const Instruction &Last = Instructions.back();
        if (Last.Op != Opcode::Return && Last.Op != Opcode::CloseUpvalues)
            Fail(Last, "the function does not end with RETURN");
        for (std::size_t Node = 1; Node < Instructions.size(); ++Node)
            if (Instructions[Node].Op == Opcode::PrepareVarargs)
                Fail(Instructions[Node], "only allowed at the start of a function");
    }

    void FindJumpTargets()
    {
        JumpTargets.assign(Instructions.size(), -1);
        IsJumpTarget.assign(Instructions.size(), false);
        for (std::size_t Node = 0; Node < Instructions.size(); ++Node)
        {
            const int Target = Instructions[Node].JumpTarget();
            if (Target < 0)
                continue;
            JumpTargets[Node] = Proto.InstructionAt(unsigned(Target));
            const bool IsLongJump = Instructions[std::size_t(JumpTargets[Node])].Op == Opcode::JumpExtended;
            if (JumpTargets[Node] <= int(Node) && !IsLongJump && !CanJumpBack(Instructions[Node].Op))
                Fail(Instructions[Node], "it cannot jump backwards");
            IsJumpTarget[std::size_t(JumpTargets[Node])] = true;
        }
    }

    static bool CanJumpBack(Opcode Op)
    {
        return Op == Opcode::JumpBack || Op == Opcode::JumpExtended || Op == Opcode::NumericForLoop ||
               Op == Opcode::GenericForLoop;
    }

    // Loops

    bool LeadTogether(unsigned First, unsigned Second) const
    {
        const unsigned FirstEnd = FollowJumps(First), SecondEnd = FollowJumps(Second);
        const bool AreReturns =
            Instructions[FirstEnd].Op == Opcode::Return && Instructions[SecondEnd].Op == Opcode::Return;
        return FirstEnd == SecondEnd ||
               (AreReturns && Instructions[FirstEnd].A == Instructions[SecondEnd].A &&
                Instructions[FirstEnd].B == Instructions[SecondEnd].B);
    }

    unsigned FollowJumps(unsigned Node) const
    {
        for (unsigned Step = 0; Step < 64 && IsJump(Instructions[Node].Op); ++Step)
            Node = unsigned(JumpTargets[Node]);
        return Node;
    }

    int FindLoopEnd(unsigned PrepareNode) const
    {
        const Instruction &Prepare = Instructions[PrepareNode];
        if (Prepare.Op != Opcode::NumericForPrepare)
        {
            const unsigned Node = FollowJumps(unsigned(JumpTargets[PrepareNode]));
            return Instructions[Node].Op == Opcode::GenericForLoop && Instructions[Node].A == Prepare.A ? int(Node)
                                                                                                        : -1;
        }
        for (std::size_t Node = PrepareNode + 1; Node < Instructions.size(); ++Node)
            if (Instructions[Node].A == Prepare.A &&
                (Instructions[Node].Op == Opcode::NumericForLoop || Instructions[Node].Op == Opcode::NumericForPrepare))
                return Instructions[Node].Op == Opcode::NumericForLoop ? int(Node) : -1;
        return -1;
    }

    void CheckLoops() const
    {
        std::vector<bool> HasStart;
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            const Instruction &Prepare = Instructions[Node];
            const bool IsOldPrepare = Prepare.Op == Opcode::Jump && Parsed.Version <= 2;
            if (IsOldPrepare && !Prepare.A && FindLoopEnd(Node) < 0)
                continue;
            if (Prepare.Op != Opcode::NumericForPrepare && !IsGenericForPrepare(Prepare.Op) && !IsOldPrepare)
                continue;

            const int EndNode = FindLoopEnd(Node);
            if (EndNode < 0 || unsigned(EndNode) <= Node)
                Fail(Prepare, "the loop has no end");
            HasStart.resize(Instructions.size());
            if (IsOldPrepare)
            {
                HasStart[unsigned(EndNode)] = true;
                continue;
            }
            const Instruction &End = Instructions[unsigned(EndNode)];
            if (!LeadTogether(unsigned(JumpTargets[unsigned(EndNode)]), Node + 1))
                Fail(End, "the loop does not return to its start");
            if (Prepare.Op == Opcode::NumericForPrepare && unsigned(EndNode) + 1 < Instructions.size() &&
                !LeadTogether(unsigned(JumpTargets[Node]), unsigned(EndNode) + 1))
                Fail(Prepare, "the loop does not continue after its end");
            if ((Prepare.Op == Opcode::GenericForPrepareInext) != ((End.Aux >> 31) != 0) &&
                IsGenericForPrepare(Prepare.Op))
                Fail(End, "the loop has another kind than its start");

            if (HasStart[unsigned(EndNode)])
                Fail(End, "the loop has two starts");
            HasStart[unsigned(EndNode)] = true;
        }

        for (std::size_t Node = 0; Node < Instructions.size(); ++Node)
            if ((Instructions[Node].Op == Opcode::NumericForLoop || Instructions[Node].Op == Opcode::GenericForLoop) &&
                (HasStart.empty() || !HasStart[Node]))
                Fail(Instructions[Node], "the loop has no start");
    }

    // Calls and lists with an open number of values

    static bool KeepsOpenValues(Opcode Op)
    {
        switch (Op)
        {
        case Opcode::CloseUpvalues:
        case Opcode::NameCall:
        case Opcode::NameCallUserdata:
        case Opcode::GetImport:
        case Opcode::Move:
        case Opcode::GetUpvalue:
        case Opcode::GetGlobal:
        case Opcode::GetTableString:
        case Opcode::GetPrivateField:
        case Opcode::Coverage:
        case Opcode::FastCall:
        case Opcode::FastProtectedCall:
            return true;
        default:
            return false;
        }
    }

    void CheckOpenValues() const
    {
        bool IsOpen = false;
        for (std::size_t Node = 0; Node < Instructions.size(); ++Node)
        {
            const Instruction &Instr = Instructions[Node];
            if (IsOpen && IsJumpTarget[Node])
                Fail(Instr, "a jump leads into an open list of values");
            if (HasOpenArguments(Instr) != IsOpen && !(IsOpen && KeepsOpenValues(Instr.Op)))
                Fail(Instr, IsOpen ? "an open list of values is not used" : "the open list of values is missing");
            if (HasOpenArguments(Instr))
                IsOpen = false;
            if (HasOpenResults(Instr))
                IsOpen = true;
        }
    }

    // Instructions that belong together

    void CheckNeighbors() const
    {
        for (std::size_t Node = 0; Node < Instructions.size(); ++Node)
        {
            const Instruction &Instr = Instructions[Node];
            if (IsMethodLookup(Instr))
            {
                const bool IsCalled = Node + 1 < Instructions.size() && IsCall(Instructions[Node + 1].Op) &&
                                      Instructions[Node + 1].A == Instr.A && Instructions[Node + 1].B != 1;
                if (!IsCalled)
                    Fail(Instr, "the method is not called");
            }
            if (Instr.Op == Opcode::GetVarargs && !Proto.IsVararg)
                Fail(Instr, "the function has no variable arguments");
            if (Instr.Op == Opcode::LoadBoolean && Instr.C)
            {
                const Instruction &Other = Instructions[Node + 1];
                if (Other.Op != Opcode::LoadBoolean || Other.A != Instr.A || Other.B == Instr.B || Other.C)
                    Fail(Instr, "the other value is missing");
            }
            if (IsFastCall(Instr.Op))
                CheckFastCall(Proto, Instr);
        }
    }

    // Closures

    void CheckChildren() const
    {
        int Newest = -1;
        std::vector<bool> IsKnown(Parsed.Prototypes.size());
        for (const Instruction &Instr : Instructions)
        {
            if (Instr.Op != Opcode::NewClosure && Instr.Op != Opcode::DuplicateClosure)
                continue;

            // A function that was inlined twice can use DUPCLOSURE the first time and NEWCLOSURE the second time
            const unsigned Child = ChildOf(Instr);
            if (Instr.Op == Opcode::NewClosure && !IsKnown[Child])
            {
                if (Instr.D < Newest)
                    Fail(Instr, "the inner functions are not in order");
                Newest = Instr.D;
            }
            IsKnown[Child] = true;
        }

        std::vector<unsigned> Used;
        for (const Instruction &Instr : Instructions)
            if (Instr.Op == Opcode::NewClosure || Instr.Op == Opcode::DuplicateClosure)
                Used.push_back(ChildOf(Instr));
        std::vector<unsigned> Children = Proto.Children;

        std::ranges::sort(Children);
        if (std::ranges::adjacent_find(Children) != Children.end())
            throw Error("An inner function is listed twice");
        std::ranges::sort(Used);
        Used.erase(std::ranges::unique(Used).begin(), Used.end());
        if (Used != Children)
            throw Error("The list of inner functions is wrong");
    }

    void CheckChangedUpvalues()
    {
        Proto.ChangedUpvalues.reset();
        for (const Instruction &Instr : Instructions)
        {
            if (Instr.Op == Opcode::SetUpvalue)
                Proto.ChangedUpvalues.set(Instr.B);
            if (Instr.Captures.empty())
                continue;
            const Prototype &Child = Parsed.Prototypes[ChildOf(Instr)];
            for (std::size_t Upvalue = 0; Upvalue < Instr.Captures.size(); ++Upvalue)
            {
                if (!Child.ChangedUpvalues[Upvalue])
                    continue;
                const Capture &Captured = Instr.Captures[Upvalue];
                if (Captured.Kind == CaptureKind::Value)
                    Fail(Instr, "the closure changes a variable that was captured as a copy");
                if (Captured.Kind == CaptureKind::Upvalue)
                    Proto.ChangedUpvalues.set(Captured.Index);
            }
        }
    }

    unsigned ChildOf(const Instruction &Instr) const
    {
        return Instr.Op == Opcode::NewClosure ? Proto.Children[unsigned(Instr.D)]
                                              : Proto.Constants[unsigned(Instr.D)].Index;
    }

    // Feedback

    void CheckFeedback() const
    {
        std::size_t CallCount = 0;
        for (const Instruction &Instr : Instructions)
        {
            const bool IsLinked =
                (Instr.Op == Opcode::CallFeedback && Instr.Aux != ~0u) || Instr.Op == Opcode::Construct;
            if (!IsLinked)
                continue;
            ++CallCount;
            if (Instr.Aux >= Proto.Feedback.size())
                Fail(Instr, "the feedback slot does not exist");
            const FeedbackSlot &Slot = Proto.Feedback[Instr.Aux];
            const bool IsCall = Instr.Op == Opcode::CallFeedback;
            if (IsCall != (Slot.Kind == FeedbackKind::CallTarget) || (IsCall && Slot.Value != Instr.Pc))
                Fail(Instr, "the feedback slot belongs to something else");
        }
        if (CallCount != Proto.Feedback.size())
            throw Error("A feedback slot is not used");
    }

    // Size of the stack

    void CheckStackSize() const
    {
        constexpr unsigned LargestUnusedPart = 2;
        unsigned Used = Proto.ParameterCount;
        auto Use = [&](unsigned Register)
        {
            Used = std::max(Used, Register + 1);
        };
        for (const Instruction &Instr : Instructions)
        {
            const bool IsOpen = HasOpenArguments(Instr) || Instr.Op == Opcode::CloseUpvalues;
            ForEachReadRegister(Instr, IsOpen ? 0 : Proto.StackSize, Use);
            if (HasOpenResults(Instr))
                Use(Instr.A);
            else
                for (unsigned Register : WrittenRegisters(Instr, Proto))
                    Use(Register);
        }
        if (Proto.StackSize > Used + LargestUnusedPart)
            throw Error("The stack is larger than necessary");
    }

    // Values in registers

    void CheckRegisterValues()
    {
        FindStateNumbers();
        States.front() = State{~RegistersFrom(Proto.ParameterCount), {}};
        std::vector<unsigned> Waiting{0};
        while (!Waiting.empty())
        {
            const unsigned Node = Waiting.back();
            Waiting.pop_back();
            IsWaiting[StateNumbers[Node]] = false;
            RunFrom(Node, Waiting);
        }
    }

    void FindStateNumbers()
    {
        StateNumbers.assign(Instructions.size(), 0);
        unsigned Count = 1;
        for (std::size_t Node = 1; Node < Instructions.size(); ++Node)
            if (IsJumpTarget[Node])
                StateNumbers[Node] = Count++;
        States.assign(Count, std::nullopt);
        IsWaiting.assign(Count, false);
    }

    void RunFrom(unsigned Node, std::vector<unsigned> &Waiting)
    {
        State Current = *States[StateNumbers[Node]];
        unsigned OpenEnd = NoRegister;
        while (true)
        {
            const Instruction &Instr = Instructions[Node];
            Run(Instr, Current, OpenEnd);
            if (JumpTargets[Node] >= 0)
                Continue(unsigned(JumpTargets[Node]), Current, Waiting);
            if (!FallsThrough(Instr.Op) || (Instr.Op == Opcode::LoadBoolean && Instr.C))
                return;
            if (++Node == Instructions.size())
                Fail(Instr, "the function continues after its last instruction");
            if (IsJumpTarget[Node])
            {
                Continue(Node, Current, Waiting);
                return;
            }
        }
    }

    void Continue(unsigned Node, const State &New, std::vector<unsigned> &Waiting)
    {
        const unsigned Number = StateNumbers[Node];
        if (Merge(States[Number], New) && !IsWaiting[Number])
        {
            IsWaiting[Number] = true;
            Waiting.push_back(Node);
        }
    }

    static bool Merge(std::optional<State> &Old, const State &New)
    {
        if (!Old)
        {
            Old = New;
            return true;
        }
        const State Before = *Old;
        Old->Filled &= New.Filled;
        Old->Captured |= New.Captured;
        return !(*Old == Before);
    }

    void Run(const Instruction &Instr, State &Current, unsigned &OpenEnd) const
    {
        const bool IsClosure = Instr.Op == Opcode::NewClosure || Instr.Op == Opcode::DuplicateClosure;
        if (IsClosure)
            Current.Filled.set(Instr.A);
        if (Instr.Op != Opcode::CloseUpvalues)
            ForEachReadRegister(Instr, HasOpenArguments(Instr) ? OpenEnd : Proto.StackSize,
                                [&](unsigned Register)
                                {
                                    if (!Current.Filled[Register])
                                        Fail(Instr, "register " + std::to_string(Register) + " has no value");
                                });

        switch (Instr.Op)
        {
        case Opcode::Call:
        case Opcode::CallFeedback:
        case Opcode::GetVarargs:
            if (IsCall(Instr.Op) || !Instr.B)
                Current.Filled &= ~RegistersFrom(Instr.A);
            break;
        case Opcode::GenericForLoop:
        case Opcode::GenericForPrepare:
        case Opcode::GenericForPrepareNext:
        case Opcode::GenericForPrepareInext:
            Current.Filled &= ~RegistersFrom(Instr.A + 3);
            break;
        case Opcode::CloseUpvalues:
            Current.Captured &= ~RegistersFrom(Instr.A);
            break;
        case Opcode::Return:
            if (Current.Captured.any())
                Fail(Instr, "a captured variable is not closed");
            break;
        default:
            break;
        }

        if (HasOpenResults(Instr))
            OpenEnd = Instr.A;
        else
            for (unsigned Register : WrittenRegisters(Instr, Proto))
                Current.Filled.set(Register);
        for (const Capture &Captured : Instr.Captures)
            if (Captured.Kind == CaptureKind::Reference)
                Current.Captured.set(Captured.Index);
    }
};
}

void CheckFunction(Chunk &Parsed, unsigned PrototypeId)
{
    FunctionChecker(Parsed, PrototypeId).Check();
}
}
