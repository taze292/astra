#include "KnownBranches.hpp"

#include "KnownValues.hpp"
#include "RegisterUse.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr std::size_t MaxCells = 4000000;

class BranchRemover
{
public:
    BranchRemover(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
        : Proto(Proto), Blocks(Blocks), Budget(Budget), Values(Proto, Blocks, Budget)
    {
    }

    void Run()
    {
        Values.Find();
        std::vector<unsigned> Shortened;
        for (unsigned Block = 0; Block < Blocks.size(); ++Block)
            if (Values.IsReached(Block) && RemoveBranch(Block))
                Shortened.push_back(Block);
        for (unsigned Block : Shortened)
            RemoveUnusedValues(Blocks[Block]);
    }

private:
    const Prototype &Proto;
    std::vector<CodeBlock> &Blocks;
    AnalysisBudget &Budget;
    KnownValues Values;

    bool RemoveBranch(unsigned Block)
    {
        const auto Taken = Values.FindResult(Block, Values.After(Block));
        if (!Taken)
            return false;
        auto &Current = Blocks[Block];
        Current.Next = *Taken ? Current.Target : Current.Next;
        Current.Target = CodeBlock::None;
        --Current.End;
        return true;
    }

    // Values that only the removed branches used

    static bool IsCalculation(const Instruction &Instr)
    {
        switch (Instr.Op)
        {
        case Opcode::LoadNil:
        case Opcode::LoadBoolean:
        case Opcode::LoadNumber:
        case Opcode::LoadConstant:
        case Opcode::LoadConstantExtended:
        case Opcode::Move:
        case Opcode::Not:
            return true;
        default:
            return false;
        }
    }

    void RemoveUnusedValues(CodeBlock &Block)
    {
        while (!Block.IsEmpty())
        {
            const auto &Last = Proto.Instructions[Block.End - 1];
            if (!IsCalculation(Last) || Values.IsCaptured(Last.A) || IsReadAfter(Block, Last.A))
                return;
            --Block.End;
        }
    }

    bool IsReadAfter(const CodeBlock &Start, unsigned Register)
    {
        std::vector<bool> IsSeen(Blocks.size());
        std::vector<unsigned> Waiting{Start.Next};
        while (!Waiting.empty())
        {
            const unsigned Index = Waiting.back();
            Waiting.pop_back();
            if (Index == CodeBlock::None || IsSeen[Index])
                continue;
            IsSeen[Index] = true;
            bool IsReplaced = false;
            for (unsigned Node = Blocks[Index].First; Node < Blocks[Index].End && !IsReplaced; ++Node)
            {
                Budget.Spend();
                const auto &Instr = Proto.Instructions[Node];
                const auto Read = ReadRegisters(Instr, Proto);
                const bool IsRead = std::ranges::find(Read, Register) != Read.end();
                if (IsRead && Instr.Op != Opcode::CloseUpvalues)
                    return true;
                const auto Written = WrittenRegisters(Instr, Proto);
                IsReplaced = std::ranges::find(Written, Register) != Written.end();
            }
            if (IsReplaced)
                continue;
            Waiting.push_back(Blocks[Index].Next);
            Waiting.push_back(Blocks[Index].Target);
        }
        return false;
    }
};
}

void RemoveKnownBranches(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
{
    if (Blocks.size() * std::max(1u, Proto.StackSize) <= MaxCells)
        BranchRemover(Proto, Blocks, Budget).Run();
}

// Jumps that never happen lead back to the code that runs, so they can stay visible

void SeparateDeadCode(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
{
    if (Blocks.size() * std::max(1u, Proto.StackSize) > MaxCells)
        return;
    KnownValues Values(Proto, Blocks, Budget);
    Values.Find();
    std::vector<bool> IsSeen(Blocks.size());
    for (unsigned Index = 0; Index < Blocks.size(); ++Index)
    {
        if (!Values.IsReached(Index))
            continue;
        const auto Taken = Values.FindResult(Index, Values.After(Index));
        if (!Taken)
            continue;
        const unsigned Live = *Taken ? Blocks[Index].Target : Blocks[Index].Next;
        std::vector<unsigned *> Waiting{*Taken ? &Blocks[Index].Next : &Blocks[Index].Target};
        while (!Waiting.empty())
        {
            unsigned &Next = *Waiting.back();
            Waiting.pop_back();
            if (Next == CodeBlock::None)
                continue;
            Budget.Spend();
            if (Values.IsReached(Next) || IsSeen[Next])
            {
                Next = Live;
                continue;
            }
            IsSeen[Next] = true;
            auto &Dead = Blocks[Next];
            if (!Dead.IsEmpty() && IsLoopInstruction(Proto.Instructions[Dead.End - 1].Op))
                continue;
            Waiting.push_back(&Dead.Next);
            Waiting.push_back(&Dead.Target);
        }
    }
}
}
