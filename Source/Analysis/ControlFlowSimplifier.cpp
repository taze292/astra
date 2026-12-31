#include "ControlFlowSimplifier.hpp"

#include "CodeLayout.hpp"
#include "FlattenedLoops.hpp"
#include "KnownValues.hpp"
#include "RegisterUse.hpp"
#include "UnreadValues.hpp"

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
    RegisterSet Tables;
    bool HasTest = false;
    for (const auto &Instr : Proto.Instructions)
    {
        HasTest |= IsConditionalJump(Instr.Op);
        if (IsPureCalculation(Instr) && Instr.Op != Opcode::Move && Instr.Op != Opcode::Not)
            Constants.set(Instr.A);
        if (Instr.Op == Opcode::NewTable)
            Tables.set(Instr.A);
    }
    if (!HasTest)
        return false;
    for (const auto &Instr : Proto.Instructions)
        if ((Instr.Op == Opcode::Move || Instr.Op == Opcode::Not || Instr.Op == Opcode::Length ||
             IsNumberCalculation(Instr)) &&
            std::ranges::all_of(
                ReadRegisters(Instr, Proto), [&](unsigned Register)
                { return Constants.test(Register) || (Instr.Op == Opcode::Length && Tables.test(Register)); }))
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
        return (Proto.HasUnusualLayout || CanBeSimplified(Proto)) && Simplify();
    }

    // Without names of variables, a value that nothing reads tells nothing

    bool RemoveUnreadCode()
    {
        HasUnread = Proto.HasUnusualLayout || Proto.Locals.empty();
        return HasUnread && MayHaveUnreadValues(Proto) && Simplify();
    }

private:
    Prototype &Proto;
    AnalysisBudget &Budget;
    std::vector<CodeBlock> Blocks;
    RegisterSet Unneeded;
    std::set<unsigned> RemovedPcs;
    std::vector<bool> KeptTests;
    bool HasUnread = false;
    bool IsRemovingValues = false;
    std::set<unsigned> FreedCalls;

    bool Simplify()
    {
        Blocks = FindCodeBlocks(Proto);
        if (Blocks.size() * std::max(1u, Proto.StackSize) > MaxCells)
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
        if (HasUnread || Proto.HasUnusualLayout)
            Unneeded.set();
        if (HasChanged || HasUnread || Proto.HasUnusualLayout)
        {
            IsRemovingValues = true;
            do
                RemovedPcs.merge(RemoveUnreadValues(Proto, Blocks, Unneeded, FreedCalls, Budget));
            while (RemoveEmptyTests());
        }
        if (!HasChanged && RemovedPcs.empty())
        {
            Proto.Instructions.resize(OldSize);
            return false;
        }
        MoveDebugStarts(unsigned(OldSize));
        WriteCodeLayout(Proto, Blocks, Budget, !IsUntangled);
        Proto.IsSimplified = true;
        return true;
    }

    // Tests with only one possible result

    bool RemoveTests(bool IsUntangled)
    {
        KnownValues Values(Proto, Blocks, Budget);
        Values.Find();
        bool HasChanged = false;
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            auto &Block = Blocks[Index];
            if (!Values.IsReached(Index) || Block.IsEmpty() || Block.Target == None)
                continue;
            const auto Taken = Values.FindResult(Index, Values.After(Index));
            if (Taken && (IsUntangled || ComparesConstants(Block) || !IsLoopTest(Index, Values)))
            {
                RemoveTest(Block, *Taken ? Block.Target : Block.Next);
                HasChanged = true;
            }
        }
        return RemoveEmptyTests() || HasChanged;
    }

    // Tests that go to the same place either way

    bool RemoveEmptyTests()
    {
        bool HasChanged = false;
        SkipEmptyBlocks(Blocks);
        KeptTests.resize(Blocks.size());
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            auto &Block = Blocks[Index];
            const bool IsEmptyTest = !Block.IsEmpty() && Block.Target != None && Block.Target == Block.Next &&
                                     (HasPureTest(Proto.Instructions[Block.End - 1].Op) || ComparesConstants(Block));
            if (!IsEmptyTest || KeptTests[Index])
                continue;
            KeptTests[Index] = UsesNewValue(Block) && !(IsRemovingValues && CanLoseValue(Block));
            if (KeptTests[Index])
                continue;
            if (Block.End - Block.First > 1)
                FreedCalls.insert(Proto.Instructions[Block.End - 2].Pc);
            RemoveTest(Block, Block.Next);
            HasChanged = true;
        }
        return HasChanged;
    }

    bool LoadsConstant(const CodeBlock &Block, unsigned End, unsigned Register) const
    {
        for (unsigned Node = End; Node-- > Block.First && Node + 2 >= End;)
            if (const auto &Instr = Proto.Instructions[Node]; Instr.A == Register)
                return Instr.Op == Opcode::LoadNumber || Instr.Op == Opcode::LoadConstant ||
                       Instr.Op == Opcode::LoadBoolean || Instr.Op == Opcode::LoadNil;
        return false;
    }

    bool ComparesConstants(const CodeBlock &Block) const
    {
        const auto &Test = Proto.Instructions[Block.End - 1];
        const bool HasTwoSides = Test.Op >= Opcode::JumpIfEqual && Test.Op <= Opcode::JumpIfNotLess;
        const unsigned Last = Block.End - 1;
        if (HasTwoSides)
            return LoadsConstant(Block, Last, Test.A) && LoadsConstant(Block, Last, Test.Aux);
        if (Last == Block.First || !HasPureTest(Test.Op))
            return false;
        const auto &Choice = Proto.Instructions[Last - 1];
        return (Choice.Op == Opcode::And || Choice.Op == Opcode::Or) && Choice.A == Test.A &&
               LoadsConstant(Block, Last - 1, Choice.B) && LoadsConstant(Block, Last - 1, Choice.C);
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

    bool CanLoseValue(const CodeBlock &Block) const
    {
        const auto &Last = Proto.Instructions[Block.End - 2];
        if (IsCall(Last.Op) || Proto.HasUnusualLayout)
            return true;
        for (unsigned Node = Block.End - 2; Node-- > Block.First;)
        {
            const auto Written = WrittenRegisters(Proto.Instructions[Node], Proto);
            if (std::ranges::find(Written, Last.B) != Written.end())
                return Proto.Instructions[Node].Op == Opcode::NewTable;
        }
        return false;
    }

    void RemoveTest(CodeBlock &Block, unsigned Next)
    {
        --Block.End;
        for (unsigned Register : ReadRegisters(Proto.Instructions[Block.End], Proto))
            Unneeded.set(Register);
        Block.Target = None;
        Block.Next = Next;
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

bool RemoveUnreadCode(Chunk &Parsed, std::size_t MaxWork)
{
    AnalysisBudget Budget{MaxWork};
    bool HasChanged = false;
    for (auto &Proto : Parsed.Prototypes)
        HasChanged |= FunctionSimplifier(Proto, Budget).RemoveUnreadCode();
    return HasChanged;
}
}
