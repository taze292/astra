#include "ForLoopFinder.hpp"

#include "CodeBlocks.hpp"
#include "LoopAnalysis.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <optional>

namespace Astra
{
namespace
{
constexpr unsigned HiddenRegisters = 3;

class ForLoopFinder
{
public:
    explicit ForLoopFinder(const FunctionState &Function)
        : Function(Function), Instructions(Function.Proto.Instructions), Blocks(FindCodeBlocks(Function.Proto))
    {
        SkipEmptyBlocks(Blocks);
        EdgeList Edges(Blocks.size());
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
            if (IsReachable(Index))
                for (unsigned Next : {Blocks[Index].Target, Blocks[Index].Next})
                    if (Next != None)
                        Edges[Index].push_back(Next);
        Sources = ReverseEdges(Edges);
    }

    std::vector<ForLoop> Find()
    {
        std::vector<ForLoop> Loops;
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
            if (auto Found = ReadLoop(Index))
                Loops.push_back(std::move(*Found));
        return Loops;
    }

private:
    struct Candidate
    {
        unsigned Prepare;
        bool IsNumeric;
        unsigned Body;
        unsigned Exit;
        std::vector<unsigned> Tails;
        unsigned FirstRegister;
        unsigned OwnRegisters = HiddenRegisters;
    };

    const FunctionState &Function;
    const std::vector<Instruction> &Instructions;
    std::vector<CodeBlock> Blocks;
    EdgeList Sources;

    bool IsReachable(unsigned Index) const
    {
        return Function.Flow.IsReachable(Blocks[Index].First);
    }

    const Instruction &LastOf(unsigned Index) const
    {
        const auto &Block = Blocks[Index];
        return Instructions[Block.IsEmpty() ? Block.First : Block.End - 1];
    }

    std::optional<ForLoop> ReadLoop(unsigned Index) const
    {
        const auto &Prepare = LastOf(Index);
        Candidate Loop{Index,    Prepare.Op == Opcode::NumericForPrepare, Blocks[Index].Next, Blocks[Index].Target, {},
                       Prepare.A};
        if (!IsReachable(Index) || (!Loop.IsNumeric && !IsGenericForPrepare(Prepare.Op)))
            return std::nullopt;

        const unsigned FirstTail = Blocks[Index].Target;
        if (!Loop.IsNumeric)
        {
            const auto &Tail = Instructions[Blocks[FirstTail].First];
            if (Tail.Op != Opcode::GenericForLoop || Tail.A != Prepare.A)
                return std::nullopt;
            Loop.Body = Blocks[FirstTail].Target;
            Loop.Exit = Blocks[FirstTail].Next;
            Loop.OwnRegisters += LoopVariableCount(Tail);
            Loop.Tails.push_back(FirstTail);
        }
        for (unsigned Source : Sources[Loop.Body])
            if (Source != FirstTail && IsTail(Source, Loop))
                Loop.Tails.push_back(Source);
        if (!IsSafe(Loop))
            return std::nullopt;

        ForLoop Result{Function.NodeAt(Prepare.Pc), {}, Blocks[Loop.Body].First, Blocks[Loop.Exit].First};
        for (unsigned Tail : Loop.Tails)
            Result.Tails.push_back(Function.NodeAt(LastOf(Tail).Pc));
        return Result;
    }

    bool IsTail(unsigned Index, const Candidate &Loop) const
    {
        const auto &Tail = LastOf(Index);
        const bool IsSameLoop = Tail.Op == (Loop.IsNumeric ? Opcode::NumericForLoop : Opcode::GenericForLoop) &&
                                Tail.A == Loop.FirstRegister && Blocks[Index].Target == Loop.Body &&
                                Blocks[Index].Next == Loop.Exit;
        return IsSameLoop && (Loop.IsNumeric || HiddenRegisters + LoopVariableCount(Tail) == Loop.OwnRegisters);
    }

    // Checking that a for loop does the same

    bool IsSafe(const Candidate &Loop) const
    {
        if (HasLiveRegister(Loop.Exit, Loop.FirstRegister, Loop.OwnRegisters))
            return false;
        const unsigned HiddenOnly = Loop.IsNumeric ? HiddenRegisters - 1 : HiddenRegisters;
        if (Loop.Tails.empty())
            return !HasLiveRegister(Loop.Body, Loop.FirstRegister, HiddenOnly);

        std::vector<bool> IsInside(Blocks.size());
        std::vector<unsigned> Inside;
        auto Add = [&](unsigned Index)
        {
            if (!IsInside[Index])
                Inside.push_back(Index);
            IsInside[Index] = true;
        };
        for (unsigned Tail : Loop.Tails)
            Add(Tail);
        for (std::size_t Position = 0; Position < Inside.size(); ++Position)
        {
            const unsigned Index = Inside[Position];
            if (Index == 0 || Index == Loop.Prepare)
                return false;
            Function.Program.Budget.Spend(1 + Sources[Index].size());
            const bool IsStart = Index == (Loop.IsNumeric ? Loop.Body : Loop.Tails.front());
            for (unsigned Source : Sources[Index])
                if (!IsStart || Source != Loop.Prepare)
                    Add(Source);
        }

        auto IsLoopTail = [&](unsigned Index)
        {
            return std::ranges::find(Loop.Tails, Index) != Loop.Tails.end();
        };
        return std::ranges::all_of(Inside,
                                   [&](unsigned Index)
                                   {
                                       if (IsLoopTail(Index))
                                           return (IsInside[Loop.Body] ||
                                                   !HasLiveRegister(Loop.Body, Loop.FirstRegister, HiddenOnly)) &&
                                                  KeepsHiddenRegisters(Loop, Index, Blocks[Index].End - 1);
                                       for (unsigned Next : {Blocks[Index].Target, Blocks[Index].Next})
                                           if (Next != None && !IsInside[Next] &&
                                               HasLiveRegister(Next, Loop.FirstRegister, HiddenRegisters))
                                               return false;
                                       return KeepsHiddenRegisters(Loop, Index, Blocks[Index].End);
                                   });
    }

    bool HasLiveRegister(unsigned Index, unsigned First, unsigned Count) const
    {
        for (unsigned Register = First; Register < First + Count; ++Register)
            if (Function.Flow.LiveIn[Blocks[Index].First].test(Register))
                return true;
        return false;
    }

    bool KeepsHiddenRegisters(const Candidate &Loop, unsigned Index, unsigned End) const
    {
        const unsigned ReadLimit = Loop.FirstRegister + (Loop.IsNumeric ? HiddenRegisters - 1 : HiddenRegisters);
        auto IsBelow = [&](unsigned Limit)
        {
            return [First = Loop.FirstRegister, Limit](unsigned Register)
            {
                return Register >= First && Register < Limit;
            };
        };
        for (unsigned Node = Blocks[Index].First; Node < End; ++Node)
        {
            Function.Program.Budget.Spend();
            const auto &Instr = Instructions[Node];
            if (Instr.Op == Opcode::CloseUpvalues)
                continue;
            if (std::ranges::any_of(ReadRegisters(Instr, Function.Proto), IsBelow(ReadLimit)) ||
                std::ranges::any_of(WrittenRegisters(Instr, Function.Proto),
                                    IsBelow(Loop.FirstRegister + HiddenRegisters)))
                return false;
        }
        return true;
    }
};
}

std::vector<ForLoop> FindForLoops(const FunctionState &Function)
{
    return ForLoopFinder(Function).Find();
}
}
