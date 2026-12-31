#include "SameBlocks.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <tuple>

namespace Astra
{
namespace
{
constexpr unsigned None = CodeBlock::None;
constexpr unsigned MaxCopiedReturn = 8;

using InstructionKey = std::array<std::uint32_t, 7>;

bool IsForPrepare(Opcode Op)
{
    return Op == Opcode::NumericForPrepare || IsGenericForPrepare(Op);
}

// Blocks with the same code that also continue the same way do the same

class BlockMerger
{
public:
    BlockMerger(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
        : Proto(Proto), Blocks(Blocks), Budget(Budget)
    {
    }

    void Run()
    {
        SeparateLoopStarts();
        SkipEmptyBlocks(Blocks);
        FindReached();
        FindFirstGroups();
        while (SplitGroups())
            continue;
        if (GroupCount < std::size_t(std::ranges::count(IsReached, true)))
            UseFirstOfGroups();
    }

private:
    const Prototype &Proto;
    std::vector<CodeBlock> &Blocks;
    AnalysisBudget &Budget;

    std::vector<bool> IsReached;
    std::vector<bool> IsSwapped;
    std::vector<unsigned> GroupOf;
    std::size_t GroupCount = 0;

    // Different code before the same loop must not hide that the loop is the same

    void SeparateLoopStarts()
    {
        for (std::size_t Index = 0, Count = Blocks.size(); Index < Count; ++Index)
        {
            auto &Block = Blocks[Index];
            if (Block.End - Block.First < 2 || !IsForPrepare(Proto.Instructions[Block.End - 1].Op))
                continue;
            CodeBlock Start = Block;
            Start.First = Block.End - 1;
            --Block.End;
            Block.Target = None;
            Block.Next = unsigned(Blocks.size());
            Blocks.push_back(Start);
        }
    }

    void FindReached()
    {
        IsReached.assign(Blocks.size(), false);
        std::vector<unsigned> Pending{0};
        while (!Pending.empty())
        {
            const unsigned Index = Pending.back();
            Pending.pop_back();
            if (Index == None || IsReached[Index])
                continue;
            IsReached[Index] = true;
            Pending.push_back(Blocks[Index].Next);
            Pending.push_back(Blocks[Index].Target);
        }
    }

    // Groups of blocks that could be the same

    InstructionKey KeyOf(unsigned Node, bool IsJump, bool &IsOpposite) const
    {
        const auto &Instr = Proto.Instructions[Node];
        auto Op = Instr.Op;
        auto Aux = Instr.Aux;
        if (IsJump && IsConditionalJump(Op))
        {
            const Opcode Opposite = OppositeJump(Op);
            IsOpposite = Opposite == Op ? (Aux >> 31) != 0 : Opposite < Op;
            Op = std::min(Op, Opposite);
            if (Opposite == Instr.Op)
                Aux &= ~(1u << 31);
        }
        const unsigned Skipped = Op == Opcode::LoadBoolean ? 0 : Instr.C;
        const bool HasNoNumber = IsJump || Op == Opcode::LoadBoolean;
        return {unsigned(Op), Instr.A, Instr.B, Skipped, HasNoNumber ? 0u : unsigned(Instr.D), unsigned(Instr.E), Aux};
    }

    void FindFirstGroups()
    {
        std::map<std::vector<InstructionKey>, unsigned> Known;
        GroupOf.assign(Blocks.size(), None);
        IsSwapped.assign(Blocks.size(), false);
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            if (!IsReached[Index])
                continue;
            const auto &Block = Blocks[Index];
            Budget.Spend(1 + Block.End - Block.First);
            std::vector<InstructionKey> Code;
            bool IsOpposite = false;
            for (unsigned Node = Block.First; Node < Block.End; ++Node)
            {
                Code.push_back(KeyOf(Node, Block.Target != None && Node + 1 == Block.End, IsOpposite));
                for (const auto &Taken : Proto.Instructions[Node].Captures)
                    Code.push_back({unsigned(Taken.Kind), Taken.Index});
            }
            IsSwapped[Index] = IsOpposite;
            GroupOf[Index] = Known.emplace(std::move(Code), unsigned(Known.size())).first->second;
        }
        GroupCount = Known.size();
    }

    unsigned GroupAt(unsigned Index) const
    {
        return Index == None ? None : GroupOf[Index];
    }

    bool SplitGroups()
    {
        std::map<std::tuple<unsigned, unsigned, unsigned>, unsigned> Known;
        std::vector<unsigned> Groups(Blocks.size(), None);
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
        {
            if (!IsReached[Index])
                continue;
            Budget.Spend();
            unsigned First = GroupAt(Blocks[Index].Target);
            unsigned Second = GroupAt(Blocks[Index].Next);
            if (IsSwapped[Index])
                std::swap(First, Second);
            Groups[Index] =
                Known.emplace(std::tuple(GroupOf[Index], First, Second), unsigned(Known.size())).first->second;
        }
        const bool HasChanged = Known.size() > GroupCount;
        GroupCount = Known.size();
        GroupOf = std::move(Groups);
        return HasChanged;
    }

    // Short ends stay copied, because leaving in several places reads better than jumping to one

    bool IsShortEnd(const CodeBlock &Block) const
    {
        return !Block.IsEmpty() && Block.End - Block.First <= MaxCopiedReturn &&
               Proto.Instructions[Block.End - 1].Op == Opcode::Return;
    }

    void UseFirstOfGroups()
    {
        std::vector<unsigned> First(GroupCount, None);
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
            if (IsReached[Index] && First[GroupOf[Index]] == None)
                First[GroupOf[Index]] = Index;
        for (auto &Block : Blocks)
            for (auto Slot : {&CodeBlock::Target, &CodeBlock::Next})
                if (Block.*Slot != None && IsReached[Block.*Slot] && !IsShortEnd(Blocks[Block.*Slot]))
                    Block.*Slot = First[GroupOf[Block.*Slot]];
    }
};
}

void MergeSameBlocks(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
{
    BlockMerger(Proto, Blocks, Budget).Run();
}
}
