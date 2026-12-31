#include "UnreadValues.hpp"

#include "KnownValues.hpp"
#include "RegisterUse.hpp"

namespace Astra
{
namespace
{
constexpr unsigned None = CodeBlock::None;

bool ChangesTable(Opcode Op)
{
    return Op == Opcode::SetTable || Op == Opcode::SetTableString || Op == Opcode::SetTableNumber ||
           Op == Opcode::SetList;
}

// In normal code, a table that nothing reads still tells what the script is about

bool HasTableContent(Opcode Op)
{
    return ChangesTable(Op) || Op == Opcode::DuplicateTable;
}

bool ReadsTable(Opcode Op)
{
    return Op == Opcode::Length || Op == Opcode::GetTable || Op == Opcode::GetTableString ||
           Op == Opcode::GetTableNumber;
}

unsigned ResultRegister(const Instruction &Instr)
{
    return ChangesTable(Instr.Op) && Instr.Op != Opcode::SetList ? Instr.B : Instr.A;
}

void MoveBefore(const Prototype &Proto, const Instruction &Instr, RegisterSet &Live)
{
    for (unsigned Register : WrittenRegisters(Instr, Proto))
        if (Register < Live.size())
            Live.reset(Register);
    if (Instr.Op != Opcode::CloseUpvalues)
        ForEachReadRegister(Instr, Proto.StackSize, [&](unsigned Register) { Live.set(Register); });
}

class UnreadValueRemover
{
public:
    UnreadValueRemover(Prototype &Proto, std::vector<CodeBlock> &Blocks, const RegisterSet &Removable,
                       const std::set<unsigned> &FreedCalls, AnalysisBudget &Budget)
        : Proto(Proto), Blocks(Blocks), Removable(Removable), FreedCalls(FreedCalls), Budget(Budget), Values(Proto, Blocks, Budget)
    {
    }

    std::set<unsigned> Run()
    {
        FindSafeInstructions();
        while (RemoveOnce())
            continue;
        return std::move(RemovedPcs);
    }

private:
    Prototype &Proto;
    std::vector<CodeBlock> &Blocks;
    RegisterSet Removable;
    const std::set<unsigned> &FreedCalls;
    AnalysisBudget &Budget;
    KnownValues Values;

    std::vector<bool> IsSafe;
    std::vector<RegisterSet> LiveAtStart;
    RegisterSet FreedTables;
    std::set<unsigned> RemovedPcs;

    void FindSafeInstructions()
    {
        Values.Find();
        IsSafe.resize(Proto.Instructions.size());
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            if (!Values.IsReached(Index))
                continue;
            ValueList Known = Values.Before(Index);
            for (unsigned Node = Blocks[Index].First; Node < Blocks[Index].End; ++Node)
            {
                const auto &Instr = Proto.Instructions[Node];
                IsSafe[Node] = Values.CanSkip(Instr, Known) && !Values.IsCaptured(ResultRegister(Instr));
                Values.Execute(Instr, Known);
            }
        }
    }

    bool IsUnread(unsigned Node, const RegisterSet &Live) const
    {
        const auto &Instr = Proto.Instructions[Node];
        const unsigned Register = ResultRegister(Instr);
        const bool IsContent = HasTableContent(Instr.Op) && !Proto.HasUnusualLayout && !FreedTables.test(Register);
        return IsSafe[Node] && !IsContent && Removable.test(Register) && !Live.test(Register);
    }

    RegisterSet LiveAtEnd(const CodeBlock &Block) const
    {
        RegisterSet Live;
        if (Block.Next != None)
            Live |= LiveAtStart[Block.Next];
        if (Block.Target != None)
            Live |= LiveAtStart[Block.Target];
        return Live;
    }

    // Values that only unread values use are unread as well

    void FindLiveRegisters()
    {
        LiveAtStart.assign(Blocks.size(), {});
        for (bool HasChanged = true; HasChanged;)
        {
            HasChanged = false;
            for (unsigned Index = unsigned(Blocks.size()); Index-- > 0;)
            {
                if (!Values.IsReached(Index))
                    continue;
                RegisterSet Live = LiveAtEnd(Blocks[Index]);
                Budget.Spend(1 + Blocks[Index].End - Blocks[Index].First);
                for (unsigned Node = Blocks[Index].End; Node-- > Blocks[Index].First;)
                    if (!IsUnread(Node, Live))
                        MoveBefore(Proto, Proto.Instructions[Node], Live);
                HasChanged |= Live != LiveAtStart[Index];
                LiveAtStart[Index] = Live;
            }
        }
    }

    bool RemoveOnce()
    {
        FindLiveRegisters();
        const RegisterSet OldRemovable = Removable;
        const RegisterSet OldFreedTables = FreedTables;
        bool HasChanged = false;
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            if (!Values.IsReached(Index))
                continue;
            RegisterSet Live = LiveAtEnd(Blocks[Index]);
            RegisterSet Freed;
            std::vector<unsigned> Kept;
            for (unsigned Node = Blocks[Index].End; Node-- > Blocks[Index].First;)
            {
                const auto &Instr = Proto.Instructions[Node];
                if (IsUnread(Node, Live))
                {
                    if (ReadsTable(Instr.Op))
                        FreedTables.set(Instr.B);
                    for (unsigned Register : ReadRegisters(Instr, Proto))
                    {
                        Removable.set(Register);
                        Freed.set(Register);
                    }
                    RemovedPcs.insert(Instr.Pc);
                    continue;
                }
                DropResult(Node, Live, Freed);
                MoveBefore(Proto, Instr, Live);
                Kept.push_back(Node);
            }
            if (Kept.size() == Blocks[Index].End - Blocks[Index].First)
                continue;
            HasChanged = true;
            KeepOnly(Blocks[Index], Kept);
        }
        return HasChanged && (Removable != OldRemovable || FreedTables != OldFreedTables);
    }

    // A call whose only result is not used anymore

    void DropResult(unsigned Node, const RegisterSet &Live, RegisterSet &Freed)
    {
        auto &Instr = Proto.Instructions[Node];
        const bool IsFreed = Freed.test(Instr.A) || FreedCalls.contains(Instr.Pc);
        if (IsCall(Instr.Op) && Instr.C == 2 && IsFreed && !Live.test(Instr.A) && !Values.IsCaptured(Instr.A))
            Instr.C = 1;
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            if (Register < Freed.size())
                Freed.reset(Register);
    }

    void KeepOnly(CodeBlock &Block, const std::vector<unsigned> &Kept)
    {
        const auto First = unsigned(Proto.Instructions.size());
        for (std::size_t Position = Kept.size(); Position-- > 0;)
        {
            const Instruction Copy = Proto.Instructions[Kept[Position]];
            Proto.Instructions.push_back(Copy);
            IsSafe.push_back(IsSafe[Kept[Position]]);
        }
        Block.First = First;
        Block.End = unsigned(Proto.Instructions.size());
    }
};
}

std::set<unsigned> RemoveUnreadValues(Prototype &Proto, std::vector<CodeBlock> &Blocks, RegisterSet Removable,
                                      const std::set<unsigned> &FreedCalls, AnalysisBudget &Budget)
{
    return UnreadValueRemover(Proto, Blocks, Removable, FreedCalls, Budget).Run();
}

// A quick check that looks at every block on its own

bool MayHaveUnreadValues(const Prototype &Proto)
{
    auto StartsBlock = [&](const Instruction &Instr)
    {
        return Instr.JumpTarget() >= 0 || Instr.Op == Opcode::Return;
    };
    auto CanBeSafe = [](const Instruction &Instr)
    {
        return IsPureCalculation(Instr) || IsNumberCalculation(Instr) || Instr.Op == Opcode::Length ||
               Instr.Op == Opcode::Concat || (Instr.Op >= Opcode::And && Instr.Op <= Opcode::OrConstant) ||
               Instr.Op == Opcode::NewTable || Instr.Op == Opcode::DuplicateTable;
    };

    std::vector<bool> IsTarget(Proto.Code.size() + 1);
    for (const auto &Instr : Proto.Instructions)
        if (Instr.JumpTarget() >= 0)
            IsTarget[unsigned(Instr.JumpTarget())] = true;

    RegisterSet ReadLater;
    RegisterSet ReadHere;
    RegisterSet ReadOrWritten;
    RegisterSet Candidates;
    for (std::size_t Node = Proto.Instructions.size(); Node-- > 0;)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (StartsBlock(Instr))
        {
            ReadHere.reset();
            ReadOrWritten.reset();
        }
        if (CanBeSafe(Instr) && !ReadHere.test(Instr.A) && !ReadOrWritten.test(Instr.A))
            Candidates.set(Instr.A);
        else if (CanBeSafe(Instr) && !ReadHere.test(Instr.A))
            return true;
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            if (Register < ReadHere.size())
            {
                ReadHere.reset(Register);
                ReadOrWritten.set(Register);
            }
        if (Instr.Op != Opcode::CloseUpvalues)
            ForEachReadRegister(Instr, Proto.StackSize, [&](unsigned Register) { ReadHere.set(Register); });
        if (IsTarget[Instr.Pc] || Node == 0 || StartsBlock(Proto.Instructions[Node - 1]))
        {
            ReadLater |= ReadHere;
            ReadHere.reset();
            ReadOrWritten.reset();
        }
    }
    return (Candidates & ~ReadLater).any();
}
}
