#include "ControlFlowSimplifier.hpp"

#include "CodeLayout.hpp"
#include "FlattenedLoops.hpp"
#include "KnownValues.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <set>

namespace Astra
{
namespace
{
constexpr unsigned None = CodeBlock::None;
constexpr std::size_t MaxCells = 4000000;
constexpr unsigned MaxJumpSteps = 64;

// Finding functions with nothing to do, without a full analysis

unsigned FollowJumps(const Prototype &Proto, unsigned Pc)
{
    for (unsigned Step = 0; Step < MaxJumpSteps; ++Step)
    {
        const auto &Instr = Proto.Instructions[unsigned(Proto.InstructionAt(Pc))];
        if (!IsJump(Instr.Op))
            break;
        Pc = unsigned(Instr.JumpTarget());
    }
    return Pc;
}

bool CanBeSimplified(const Prototype &Proto)
{
    RegisterSet Constants;
    bool HasTest = false;
    for (const auto &Instr : Proto.Instructions)
    {
        HasTest |= IsConditionalJump(Instr.Op);
        if (IsPureCalculation(Instr) && Instr.Op != Opcode::Move && Instr.Op != Opcode::Not)
            Constants.set(Instr.A);
    }
    if (!HasTest)
        return false;
    for (const auto &Instr : Proto.Instructions)
        if ((Instr.Op == Opcode::Move || Instr.Op == Opcode::Not || IsNumberCalculation(Instr)) &&
            std::ranges::all_of(ReadRegisters(Instr, Proto),
                                [&](unsigned Register) { return Constants.test(Register); }))
            Constants.set(Instr.A);
    return std::ranges::any_of(Proto.Instructions,
                               [&](const Instruction &Instr)
                               {
                                   if (!IsConditionalJump(Instr.Op))
                                       return false;
                                   return Constants.test(Instr.A) ||
                                          (HasPureTest(Instr.Op) &&
                                           FollowJumps(Proto, Instr.NextPc) ==
                                               FollowJumps(Proto, unsigned(Instr.JumpTarget())));
                               });
}

// Changing one function

class FunctionSimplifier
{
public:
    FunctionSimplifier(Prototype &Proto, AnalysisBudget &Budget) : Proto(Proto), Budget(Budget) {}

    bool Run()
    {
        if (!CanBeSimplified(Proto))
            return false;
        Blocks = FindCodeBlocks(Proto);
        if (Blocks.size() < 2 || Blocks.size() * std::max(1u, Proto.StackSize) > MaxCells)
            return false;
        const auto Edges = FindBlockEdges(Proto, Blocks);
        if (!IsComplete(Proto, Blocks, FindDominators(Edges, ReverseEdges(Edges), 0, Budget)))
            return false;

        const std::size_t OldSize = Proto.Instructions.size();
        bool HasChanged = RemoveTests(false);
        const bool IsUntangled = UntangleLoops(Proto, Blocks, Unneeded, Budget);
        if (IsUntangled)
        {
            RemoveTests(true);
            HasChanged = true;
        }
        if (!HasChanged)
        {
            Proto.Instructions.resize(OldSize);
            return false;
        }
        RemoveUnneededValues();
        MoveDebugStarts(unsigned(OldSize));
        WriteCodeLayout(Proto, Blocks, Budget, !IsUntangled);
        Proto.IsSimplified = true;
        return true;
    }

private:
    Prototype &Proto;
    AnalysisBudget &Budget;
    std::vector<CodeBlock> Blocks;
    RegisterSet Unneeded;
    std::set<unsigned> RemovedPcs;

    // Tests with only one possible result

    bool RemoveTests(bool IsUntangled)
    {
        KnownValues Values(Proto, Blocks, Budget, true);
        Values.Find();
        bool HasChanged = false;
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            auto &Block = Blocks[Index];
            if (!Values.IsReached(Index) || Block.IsEmpty() || Block.Target == None)
                continue;
            const auto Taken = Values.FindResult(Index, Values.After(Index));
            if (Taken && (IsUntangled || !IsLoopTest(Index, Values)))
            {
                RemoveTest(Block, *Taken ? Block.Target : Block.Next);
                HasChanged = true;
            }
        }
        SkipEmptyBlocks(Blocks);
        for (auto &Block : Blocks)
            if (!Block.IsEmpty() && Block.Target != None && Block.Target == Block.Next &&
                HasPureTest(Proto.Instructions[Block.End - 1].Op) && !UsesNewValue(Block))
            {
                RemoveTest(Block, Block.Next);
                HasChanged = true;
            }
        return HasChanged;
    }

    bool IsLoopTest(unsigned Header, const KnownValues &Values) const
    {
        std::vector<bool> IsSeen(Blocks.size());
        std::vector<unsigned> Pending{Blocks[Header].Next, Blocks[Header].Target};
        while (!Pending.empty())
        {
            const unsigned Index = Pending.back();
            Pending.pop_back();
            if (Index == Header)
                return IsAlwaysTrue(Proto, Blocks[Header]) || HasReachableExit(Header, Values);
            if (Index == None || IsSeen[Index] || !Values.IsReached(Index))
                continue;
            IsSeen[Index] = true;
            Pending.push_back(Blocks[Index].Next);
            Pending.push_back(Blocks[Index].Target);
        }
        return false;
    }

    bool HasReachableExit(unsigned Header, const KnownValues &Values) const
    {
        const bool IsTaken = *Values.FindResult(Header, Values.After(Header));
        return Values.IsReached(IsTaken ? Blocks[Header].Next : Blocks[Header].Target);
    }

    bool UsesNewValue(const CodeBlock &Block) const
    {
        const unsigned Test = Block.End - 1;
        if (Test == Block.First)
            return false;
        const auto &Last = Proto.Instructions[Test - 1];
        const auto Written = WrittenRegisters(Last, Proto);
        return !IsPureCalculation(Last) && std::ranges::find(Written, Proto.Instructions[Test].A) != Written.end();
    }

    void RemoveTest(CodeBlock &Block, unsigned Next)
    {
        --Block.End;
        for (unsigned Register : ReadRegisters(Proto.Instructions[Block.End], Proto))
            Unneeded.set(Register);
        Block.Target = None;
        Block.Next = Next;
    }

    // Values that only the removed tests used

    void RemoveUnneededValues()
    {
        KnownValues Values(Proto, Blocks, Budget, true);
        Values.Find();
        std::vector<bool> IsSafe(Proto.Instructions.size());
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            if (!Values.IsReached(Index))
                continue;
            ValueList Known = Values.Before(Index);
            for (unsigned Node = Blocks[Index].First; Node < Blocks[Index].End; ++Node)
            {
                const auto &Instr = Proto.Instructions[Node];
                IsSafe[Node] = Values.CanSkip(Instr, Known) && !Values.IsCaptured(Instr.A);
                Values.Execute(Instr, Known);
            }
        }
        while (RemoveUnreadValues(Values, IsSafe))
        {
        }
    }

    void MoveBefore(const Instruction &Instr, RegisterSet &Live) const
    {
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            if (Register < Live.size())
                Live.reset(Register);
        if (Instr.Op != Opcode::CloseUpvalues)
            ForEachReadRegister(Instr, Proto.StackSize, [&](unsigned Register) { Live.set(Register); });
    }

    std::vector<RegisterSet> FindLiveRegisters(const KnownValues &Values)
    {
        std::vector<RegisterSet> LiveAtStart(Blocks.size());
        for (bool HasChanged = true; HasChanged;)
        {
            HasChanged = false;
            for (unsigned Index = unsigned(Blocks.size()); Index-- > 0;)
            {
                if (!Values.IsReached(Index))
                    continue;
                RegisterSet Live = LiveAtEnd(Blocks[Index], LiveAtStart);
                Budget.Spend(1 + Blocks[Index].End - Blocks[Index].First);
                for (unsigned Node = Blocks[Index].End; Node-- > Blocks[Index].First;)
                    MoveBefore(Proto.Instructions[Node], Live);
                HasChanged |= Live != LiveAtStart[Index];
                LiveAtStart[Index] = Live;
            }
        }
        return LiveAtStart;
    }

    static RegisterSet LiveAtEnd(const CodeBlock &Block, const std::vector<RegisterSet> &LiveAtStart)
    {
        RegisterSet Live;
        if (Block.Next != None)
            Live |= LiveAtStart[Block.Next];
        if (Block.Target != None)
            Live |= LiveAtStart[Block.Target];
        return Live;
    }

    bool RemoveUnreadValues(const KnownValues &Values, std::vector<bool> &IsSafe)
    {
        const auto LiveAtStart = FindLiveRegisters(Values);
        bool HasChanged = false;
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            if (!Values.IsReached(Index))
                continue;
            RegisterSet Live = LiveAtEnd(Blocks[Index], LiveAtStart);
            std::vector<unsigned> Kept;
            for (unsigned Node = Blocks[Index].End; Node-- > Blocks[Index].First;)
            {
                const auto &Instr = Proto.Instructions[Node];
                if (IsSafe[Node] && Unneeded.test(Instr.A) && !Live.test(Instr.A))
                {
                    for (unsigned Register : ReadRegisters(Instr, Proto))
                        Unneeded.set(Register);
                    RemovedPcs.insert(Instr.Pc);
                    continue;
                }
                MoveBefore(Instr, Live);
                Kept.push_back(Node);
            }
            if (Kept.size() == Blocks[Index].End - Blocks[Index].First)
                continue;
            HasChanged = true;
            const auto First = unsigned(Proto.Instructions.size());
            for (std::size_t Position = Kept.size(); Position-- > 0;)
            {
                const Instruction Copy = Proto.Instructions[Kept[Position]];
                Proto.Instructions.push_back(Copy);
                IsSafe.push_back(IsSafe[Kept[Position]]);
            }
            Blocks[Index].First = First;
            Blocks[Index].End = unsigned(Proto.Instructions.size());
        }
        return HasChanged;
    }

    // Names of variables that lost their first value

    void MoveDebugStarts(unsigned Count)
    {
        auto Writes = [&](unsigned Node, unsigned Register)
        {
            const auto Written = WrittenRegisters(Proto.Instructions[Node], Proto);
            return std::ranges::find(Written, Register) != Written.end();
        };
        std::erase_if(Proto.Locals,
                      [&](DebugLocal &Local)
                      {
                          unsigned Node = 0;
                          while (Node < Count && Proto.Instructions[Node].Pc < Local.StartPc)
                              ++Node;
                          unsigned First = Node;
                          while (First > 0 && !Writes(First - 1, Local.Register))
                              --First;
                          if (First == 0 || !RemovedPcs.contains(Proto.Instructions[First - 1].Pc))
                              return false;
                          for (; Node < Count && Proto.Instructions[Node].Pc < Local.EndPc; ++Node)
                          {
                              const auto &Instr = Proto.Instructions[Node];
                              if (!Writes(Node, Local.Register) || RemovedPcs.contains(Instr.Pc))
                                  continue;
                              Local.StartPc = Instr.NextPc;
                              return Local.StartPc >= Local.EndPc;
                          }
                          return true;
                      });
    }
};
}

bool SimplifyControlFlow(Chunk &Parsed, std::size_t MaxWork)
{
    AnalysisBudget Budget{MaxWork};
    bool HasChanged = false;
    for (auto &Proto : Parsed.Prototypes)
        HasChanged |= FunctionSimplifier(Proto, Budget).Run();
    return HasChanged;
}
}
