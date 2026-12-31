#include "FlattenedLoops.hpp"

#include "KnownValues.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace Astra
{
namespace
{
constexpr unsigned None = CodeBlock::None;
constexpr unsigned MaxRounds = 32;
constexpr unsigned MaxSteps = 256;
constexpr unsigned MaxLoops = 64;
constexpr std::size_t MinTests = 2;

using Jump = std::pair<unsigned, bool>;

bool IsTest(const Prototype &Proto, const CodeBlock &Block)
{
    return Block.Target != None && !Block.IsEmpty() && IsConditionalJump(Proto.Instructions[Block.End - 1].Op);
}

struct Path
{
    unsigned Target = None;
    std::vector<unsigned> Nodes = {};
};

// Replacing the jumps to one loop with jumps to the code that runs next

class LoopUntangler
{
public:
    LoopUntangler(Prototype &Proto, std::vector<CodeBlock> &Blocks, unsigned Header, AnalysisBudget &Budget,
                  const KnownValues &Values)
        : Proto(Proto), Blocks(Blocks), Header(Header), Budget(Budget), Values(&Values)
    {
    }

    bool Run()
    {
        for (unsigned Round = 0; Round < MaxRounds; ++Round)
        {
            if (Round > 0)
                FindValues();
            if (!Values->IsReached(Header))
                return NumberTests.size() >= MinTests;
            if (!RedirectJumps())
                return false;
        }
        return false;
    }

    const RegisterSet &TestedRegisters() const
    {
        return Tested;
    }

private:
    Prototype &Proto;
    std::vector<CodeBlock> &Blocks;
    const unsigned Header;
    AnalysisBudget &Budget;
    const KnownValues *Values;
    std::optional<KnownValues> NewValues;

    RegisterSet Tested;
    std::set<unsigned> NumberTests;
    std::map<std::pair<unsigned, std::vector<unsigned>>, unsigned> Copies;

    void FindValues()
    {
        if (!NewValues)
            Values = &NewValues.emplace(Proto, Blocks, Budget, true);
        NewValues->Find();
    }

    std::vector<Jump> JumpsTo(unsigned Block) const
    {
        std::vector<Jump> Found;
        for (unsigned Source = 0; Source < Blocks.size(); ++Source)
        {
            if (!Values->IsReached(Source))
                continue;
            if (Blocks[Source].Next == Block)
                Found.emplace_back(Source, false);
            if (Blocks[Source].Target == Block)
                Found.emplace_back(Source, true);
        }
        return Found;
    }

    bool RedirectJumps()
    {
        std::vector<Jump> Pending = JumpsTo(Header);
        std::set<Jump> Seen(Pending.begin(), Pending.end());
        std::vector<std::pair<Jump, Path>> Resolved;
        while (!Pending.empty())
        {
            const Jump Current = Pending.back();
            Pending.pop_back();
            Path Found = Follow(Current);
            if (Found.Target != None)
            {
                Resolved.emplace_back(Current, std::move(Found));
                continue;
            }
            if (!CanCopy(Current.first))
                continue;
            for (const Jump &Earlier : JumpsTo(Current.first))
                if (Seen.insert(Earlier).second)
                    Pending.push_back(Earlier);
        }
        Copies.clear();
        for (auto &[From, Found] : Resolved)
        {
            const unsigned To = AddCopy(std::move(Found));
            auto &Source = Blocks[From.first];
            (From.second ? Source.Target : Source.Next) = To;
        }
        return !Resolved.empty();
    }

    bool CanCopy(unsigned Block) const
    {
        const bool HasTest = IsTest(Proto, Blocks[Block]);
        if (Blocks[Block].Target != None && !HasTest)
            return false;
        const auto First = Proto.Instructions.begin() + std::ptrdiff_t(Blocks[Block].First);
        const auto End = Proto.Instructions.begin() + std::ptrdiff_t(Blocks[Block].End - (HasTest ? 1 : 0));
        return std::all_of(First, End, [](const Instruction &Instr)
                           { return IsPureCalculation(Instr) || IsNumberCalculation(Instr); });
    }

    unsigned AddCopy(Path Found)
    {
        if (Found.Nodes.empty())
            return Found.Target;
        auto [Known, IsNew] = Copies.emplace(std::pair(Found.Target, Found.Nodes), unsigned(Blocks.size()));
        if (!IsNew)
            return Known->second;
        CodeBlock Copy;
        Copy.First = unsigned(Proto.Instructions.size());
        for (unsigned Node : Found.Nodes)
        {
            Instruction Instr = Proto.Instructions[Node];
            Instr.NextPc = None + Instr.NextPc - Instr.Pc;
            Instr.Pc = None;
            Proto.Instructions.push_back(std::move(Instr));
        }
        Copy.End = unsigned(Proto.Instructions.size());
        Copy.Next = Found.Target;
        Blocks.push_back(Copy);
        return Known->second;
    }

    // Running the tests of the loop with the values that are known after a jump

    Path Follow(Jump From)
    {
        const auto &Source = Blocks[From.first];
        ValueList Known = Values->After(From.first);
        const auto Taken = Values->FindResult(From.first, Known);
        if (Taken && *Taken != From.second)
            return {Header};
        Values->Learn(From.first, From.second, Known);

        Path Found;
        std::vector<unsigned> Nodes;
        unsigned Block = From.second ? Source.Target : Source.Next;
        bool IsInLoop = false;
        std::set<unsigned> TestBlocks;
        std::set<unsigned> NumberBlocks;
        for (unsigned Step = 0; Step < MaxSteps && Block != None; ++Step)
        {
            Budget.Spend();
            const auto &Current = Blocks[Block];
            const bool HasTest = IsTest(Proto, Current);
            if (Current.Target != None && !HasTest)
                break;
            IsInLoop |= Block == Header;
            if (IsInLoop && !HasTest && Block != Header)
                break;

            const unsigned End = Current.End - (HasTest ? 1 : 0);
            bool IsPure = true;
            for (unsigned Node = Current.First; Node < End && IsPure; ++Node)
            {
                const auto &Instr = Proto.Instructions[Node];
                IsPure = Values->CanSkip(Instr, Known);
                Values->Execute(Instr, Known);
                Nodes.push_back(Node);
            }
            if (!IsPure)
                break;
            if (!HasTest)
            {
                Block = Current.Next;
                continue;
            }
            const auto Result = Values->FindResult(Block, Known);
            if (!Result)
                break;
            if (!TestBlocks.insert(Block).second)
                return {};
            if (AreNumbers(Proto.Instructions[Current.End - 1], Known))
                NumberBlocks.insert(Block);
            Block = *Result ? Current.Target : Current.Next;
            if (IsInLoop)
                Found = {Block, Nodes};
        }
        if (Found.Target != None)
        {
            NumberTests.insert(NumberBlocks.begin(), NumberBlocks.end());
            for (unsigned Test : TestBlocks)
                for (unsigned Register : ReadRegisters(Proto.Instructions[Blocks[Test].End - 1], Proto))
                    Tested.set(Register);
        }
        return Found;
    }

    bool AreNumbers(const Instruction &Test, const ValueList &Known) const
    {
        const auto Read = ReadRegisters(Test, Proto);
        return (Test.Op == Opcode::JumpCompareNumber || Read.size() == 2) &&
               std::ranges::all_of(Read, [&](unsigned Register)
                                   { return Known[Register].Kind == KnownValue::Content::Number; });
    }
};

// Loops that could be flattened code

unsigned FindFirstTest(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, unsigned Block)
{
    for (unsigned Step = 0; Step < MaxSteps && Block != None; ++Step)
    {
        if (IsTest(Proto, Blocks[Block]) && !IsAlwaysTrue(Proto, Blocks[Block]))
            return Block;
        const unsigned End = Blocks[Block].End - (IsTest(Proto, Blocks[Block]) ? 1 : 0);
        for (unsigned Node = Blocks[Block].First; Node < End; ++Node)
            if (!IsPureCalculation(Proto.Instructions[Node]))
                return None;
        Block = Blocks[Block].Next;
    }
    return None;
}

std::vector<bool> FindLoopBlocks(const EdgeList &Sources, const std::vector<int> &Dominators, unsigned Header,
                                 std::vector<unsigned> Pending)
{
    std::vector<bool> IsInside(Sources.size());
    IsInside[Header] = true;
    while (!Pending.empty())
    {
        const unsigned Block = Pending.back();
        Pending.pop_back();
        if (IsInside[Block] || Dominators[Block] < 0)
            continue;
        IsInside[Block] = true;
        Pending.insert(Pending.end(), Sources[Block].begin(), Sources[Block].end());
    }
    return IsInside;
}

bool HasStateRegister(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, unsigned Header,
                      const std::vector<bool> &IsInside, AnalysisBudget &Budget)
{
    std::vector<unsigned> TestCounts(Proto.StackSize);
    RegisterSet Changed;
    for (unsigned Block = 0; Block < Blocks.size(); ++Block)
    {
        if (!IsInside[Block])
            continue;
        Budget.Spend(1 + Blocks[Block].End - Blocks[Block].First);
        for (unsigned Node = Blocks[Block].First; Node < Blocks[Block].End; ++Node)
        {
            const auto &Instr = Proto.Instructions[Node];
            if (IsConditionalJump(Instr.Op))
                ForEachReadRegister(Instr, Proto.StackSize, [&](unsigned Register) { ++TestCounts[Register]; });
            if (!IsPureCalculation(Instr) && !IsNumberCalculation(Instr))
                for (unsigned Register : WrittenRegisters(Instr, Proto))
                    if (Register < Changed.size())
                        Changed.set(Register);
        }
    }
    const auto Read = ReadRegisters(Proto.Instructions[Blocks[Header].End - 1], Proto);
    return std::ranges::any_of(Read, [&](unsigned Register)
                               { return !Changed.test(Register) && TestCounts[Register] >= MinTests; });
}

std::vector<unsigned> FindLoops(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, const EdgeList &Edges,
                                const EdgeList &Sources, const std::vector<int> &Dominators, AnalysisBudget &Budget)
{
    auto Dominates = [&](unsigned First, unsigned Block)
    {
        while (Block != First && Block != 0)
            Block = unsigned(Dominators[Block]);
        return Block == First;
    };
    std::map<unsigned, std::vector<unsigned>> Ends;
    for (unsigned Block = 0; Block < Blocks.size(); ++Block)
        for (unsigned Next : Edges[Block])
            if (Dominators[Block] >= 0 && Dominates(Next, Block))
                Ends[Next].push_back(Block);
    if (Ends.empty())
        return {};

    std::vector<unsigned> Headers;
    for (const auto &[Header, LastBlocks] : Ends)
    {
        const unsigned Test = FindFirstTest(Proto, Blocks, Header);
        if (Test != None &&
            HasStateRegister(Proto, Blocks, Test, FindLoopBlocks(Sources, Dominators, Header, LastBlocks), Budget))
            Headers.push_back(Test);
    }
    return Headers;
}

bool HasOnlyNormalLoops(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
{
    const auto Edges = FindBlockEdges(Proto, Blocks);
    const auto Dominators = FindDominators(Edges, ReverseEdges(Edges), 0, Budget);
    const auto Order = ReversePostorder(Edges, 0, Budget);
    std::vector<unsigned> Position(Blocks.size());
    for (unsigned Index = 0; Index < Order.size(); ++Index)
        Position[Order[Index]] = Index;
    for (unsigned Block : Order)
        for (unsigned Next : Edges[Block])
        {
            if (Position[Next] > Position[Block])
                continue;
            unsigned Parent = Block;
            while (Position[Parent] > Position[Next])
                Parent = unsigned(Dominators[Parent]);
            if (Parent != Next)
                return false;
        }
    return true;
}
}

// All loops of a function

bool UntangleLoops(Prototype &Proto, std::vector<CodeBlock> &Blocks, RegisterSet &Unneeded, AnalysisBudget &Budget)
{
    bool HasChanged = false;
    std::set<unsigned> Tried;
    std::optional<KnownValues> Values;
    std::optional<std::vector<unsigned>> KnownHeaders;
    std::size_t HeaderWork = 0;
    for (unsigned Count = 0; Count < MaxLoops; ++Count)
    {
        if (KnownHeaders)
            Budget.Spend(HeaderWork);
        else
        {
            const std::size_t OldBudget = Budget.Remaining;
            const auto Edges = FindBlockEdges(Proto, Blocks);
            const auto Sources = ReverseEdges(Edges);
            const auto Dominators = FindDominators(Edges, Sources, 0, Budget);
            KnownHeaders = FindLoops(Proto, Blocks, Edges, Sources, Dominators, Budget);
            HeaderWork = OldBudget - Budget.Remaining;
        }
        const auto &Headers = *KnownHeaders;
        const auto Header = std::ranges::find_if(Headers, [&](unsigned Block) { return !Tried.contains(Block); });
        if (Header == Headers.end())
            break;
        Tried.insert(*Header);

        const auto OldBlocks = Blocks;
        const std::size_t OldSize = Proto.Instructions.size();
        if (!Values)
            Values.emplace(Proto, Blocks, Budget, true).Find();
        LoopUntangler Untangler(Proto, Blocks, *Header, Budget, *Values);
        if (Untangler.Run() && HasOnlyNormalLoops(Proto, Blocks, Budget))
        {
            Unneeded |= Untangler.TestedRegisters();
            Values.reset();
            KnownHeaders.reset();
            HasChanged = true;
            continue;
        }
        Blocks = OldBlocks;
        Proto.Instructions.resize(OldSize);
    }
    return HasChanged;
}
}
