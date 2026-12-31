#include "JumpGraph.hpp"

#include "CodeBlocks.hpp"
#include "ConditionBuilder.hpp"
#include "ForLoopFinder.hpp"
#include "InstructionTranslator.hpp"
#include "KnownValues.hpp"
#include "LoopAnalysis.hpp"
#include "LoopStatements.hpp"
#include "ValueBuilder.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
class JumpGraphReader
{
public:
    explicit JumpGraphReader(FunctionState &Function)
        : Function(Function), Instructions(Function.Proto.Instructions), Count(unsigned(Instructions.size())),
          Translator(Function), Values(Function, Translator), Conditions(Function, Translator, Values)
    {
    }

    JumpGraph Read()
    {
        Graph.Blocks.emplace_back();
        AddLoops();
        const unsigned First = BlockAt(0);
        Graph.Blocks[0].Next = First;
        Graph.Blocks[0].FirstNodes = {0};
        while (!Pending.empty())
        {
            const unsigned Node = *Pending.begin();
            Pending.erase(Pending.begin());
            const unsigned Index = BlockOf.at(Node);
            JumpBlock Block;
            ReadBlock(Node, Block);
            if (Translator.HasUnfinishedCall())
                throw StructureError("a call is split at " + std::to_string(Function.PcOf(Node)));
            Block.FirstNodes = {Node};
            Graph.Blocks[Index] = std::move(Block);
        }
        SkipEmptyBlocks();
        RemoveUselessBranches();
        return std::move(Graph);
    }

private:
    FunctionState &Function;
    const std::vector<Instruction> &Instructions;
    const unsigned Count;
    InstructionTranslator Translator;
    ValueBuilder Values;
    ConditionBuilder Conditions;

    JumpGraph Graph;
    std::map<unsigned, unsigned> BlockOf;
    std::set<unsigned> Pending;

    std::vector<ForLoop> Loops;
    std::vector<unsigned> LoopBodies;
    std::map<unsigned, unsigned> LoopAt;

    std::vector<CodeBlock> CodeBlocks;
    std::optional<KnownValues> Known;

    unsigned BlockAt(unsigned Node)
    {
        auto [Found, IsNew] = BlockOf.emplace(Node, unsigned(Graph.Blocks.size()));
        if (IsNew)
        {
            Graph.Blocks.emplace_back();
            Pending.insert(Node);
        }
        return Found->second;
    }

    unsigned TargetNode(const Instruction &Instr) const
    {
        return Function.NodeAt(unsigned(Instr.JumpTarget()));
    }

    void AddLoops()
    {
        Loops = FindForLoops(Function);
        for (unsigned Index = 0; Index < Loops.size(); ++Index)
        {
            LoopAt[Loops[Index].Prepare] = Index;
            for (unsigned Tail : Loops[Index].Tails)
                LoopAt[Tail] = Index;
            JumpBlock Body;
            Body.StartsLoopBody = true;
            Body.FirstNodes = {Loops[Index].Body};
            LoopBodies.push_back(unsigned(Graph.Blocks.size()));
            Graph.Blocks.push_back(std::move(Body));
        }
        for (unsigned Index = 0; Index < Loops.size(); ++Index)
        {
            const unsigned First = BlockAt(Loops[Index].Body);
            Graph.Blocks[LoopBodies[Index]].Next = First;
        }
    }

    // Reading one block

    bool OnlyFollows(unsigned Node, unsigned First, unsigned End) const
    {
        return std::ranges::all_of(Function.Flow.Predecessors[Node], [&](unsigned Source)
                                   { return !Function.Flow.IsReachable(Source) || (Source >= First && Source < End); });
    }

    void ReadBlock(unsigned Node, JumpBlock &Block)
    {
        while (true)
        {
            Function.Program.Budget.Spend();
            if (Node >= Count)
            {
                Block.End = BlockEnd::Return;
                Block.Statements.push_back(MakeStatement(StatementKind::Return));
                return;
            }

            const unsigned Start = Node;
            unsigned End = Node + 1;
            const auto &Instr = Instructions[Node];
            if (IsLoopInstruction(Instr.Op))
                return ReadLoop(Node, Block);
            if (IsConditionalJump(Instr.Op) && !Values.Build(Node, Count, Block.Statements))
                return ReadBranch(Node, Block);
            if (Node == Start)
            {
                const bool Jumps = IsJump(Instr.Op) || Instr.Op == Opcode::ComparePrototype;
                const bool AlsoJumps = Instr.Op == Opcode::LoadBoolean && Instr.C;
                if (!Jumps)
                    Translator.Translate(Instr, Block.Statements);
                if (Instr.Op == Opcode::Return)
                {
                    Block.End = BlockEnd::Return;
                    return;
                }
                Node = Jumps || AlsoJumps ? TargetNode(Instr) : Node + 1;
            }
            else
                End = Node;
            if (!OnlyFollows(Node, Start, End) || BlockOf.contains(Node))
            {
                Block.Next = BlockAt(Node);
                return;
            }
        }
    }

    void ReadBranch(unsigned Node, JumpBlock &Block)
    {
        Block.End = BlockEnd::Branch;
        try
        {
            BranchTest Test = Conditions.Build(Node, Count);
            Block.Condition = std::move(Test.Text);
            Block.Target = BlockAt(Function.NodeAt(unsigned(Test.Target)));
            Block.Next = BlockAt(Function.NodeAt(Test.Fallthrough));
        }
        catch (const StructureError &)
        {
            Translator.ForgetUnfinishedCall();
            Block.Condition = Translator.ConditionText(Instructions[Node]);
            Block.Target = BlockAt(TargetNode(Instructions[Node]));
            Block.Next = BlockAt(Node + 1);
        }
    }

    LoopNumbers FindLoopNumbers(unsigned Node)
    {
        if (!Known)
        {
            CodeBlocks = FindCodeBlocks(Function.Proto);
            Known.emplace(Function.Proto, CodeBlocks, Function.Program.Budget);
            Known->Find();
        }
        const auto Current = std::ranges::find_if(CodeBlocks, [&](const CodeBlock &Block)
                                                  { return Block.First <= Node && Node < Block.End; });
        if (Current == CodeBlocks.end() || !Known->IsReached(unsigned(Current - CodeBlocks.begin())))
            return {};
        ValueList Values = Known->Before(unsigned(Current - CodeBlocks.begin()));
        for (unsigned Earlier = Current->First; Earlier < Node; ++Earlier)
            Known->Execute(Instructions[Earlier], Values);
        const unsigned First = Instructions[Node].A;
        const auto &Step = Values[First + 1];
        return {Values[First].IsNumber() && Step.IsNumber() && Values[First + 2].IsNumber(),
                Step.Kind == KnownValue::Content::Number ? Step.Number : 0};
    }

    void ReadLoop(unsigned Node, JumpBlock &Block)
    {
        const auto &Instr = Instructions[Node];
        const bool IsPrepare = Instr.Op == Opcode::NumericForPrepare || IsGenericForPrepare(Instr.Op);
        const auto Known = LoopAt.find(Node);
        if (Known != LoopAt.end() && !IsPrepare)
            Block.Next = LoopBodies[Known->second];
        else if (Known != LoopAt.end())
        {
            const auto &Loop = Loops[Known->second];
            const unsigned BodyPc = Function.PcOf(Loop.Body);
            Block.End = BlockEnd::ForLoop;
            Block.Loop = Instr.Op == Opcode::NumericForPrepare
                             ? MakeNumericLoop(Function, Instr, BodyPc)
                             : MakeGenericLoop(Function, Instr, Instructions[Loop.Tails.front()], BodyPc);
            Block.Target = LoopBodies[Known->second];
            Block.Next = BlockAt(Loop.Exit);
        }
        else if (IsGenericForPrepare(Instr.Op))
        {
            const unsigned Tail = TargetNode(Instr);
            StartGenericLoop(Function, Instr, LoopVariableCount(Instructions[Tail]), Block.Statements);
            Block.Next = BlockAt(Tail);
        }
        else
        {
            Block.End = BlockEnd::Branch;
            if (Instr.Op == Opcode::GenericForLoop)
                Block.Condition = ContinueGenericLoop(Function, Instr, Block.Statements);
            else if (IsPrepare)
                Block.Condition = StartNumericLoop(Function, Instr, FindLoopNumbers(Node), Block.Statements);
            else
                Block.Condition = ContinueNumericLoop(Function, Instr, FindLoopNumbers(Node), Block.Statements);
            Block.Target = BlockAt(IsPrepare ? Node + 1 : TargetNode(Instr));
            Block.Next = BlockAt(IsPrepare ? TargetNode(Instr) : Node + 1);
        }
    }

    // Removing blocks that do nothing

    void SkipEmptyBlocks()
    {
        auto Skip = [&](unsigned &Index)
        {
            for (std::size_t Step = 0; Step < Graph.Blocks.size() && Index != None; ++Step)
            {
                const auto &Block = Graph.Blocks[Index];
                const bool IsEmpty = Block.End == BlockEnd::Jump && Block.Statements.empty() && !Block.StartsLoopBody;
                if (!IsEmpty || Block.Next == Index)
                    break;
                Function.Program.Budget.Spend();
                Index = Block.Next;
            }
        };
        for (auto &Block : Graph.Blocks)
        {
            Skip(Block.Next);
            Skip(Block.Target);
        }
    }

    void RemoveUselessBranches()
    {
        for (auto &Block : Graph.Blocks)
        {
            if (Block.End != BlockEnd::Branch || Block.Target != Block.Next)
                continue;
            Block.Statements.push_back(MakeStatement(StatementKind::If, std::move(Block.Condition)));
            Block.End = BlockEnd::Jump;
            Block.Target = None;
        }
    }
};
}

EdgeList JumpGraph::FindEdges() const
{
    EdgeList Edges(Blocks.size());
    std::vector<bool> IsSeen(Blocks.size());
    std::vector<unsigned> Pending{0};
    IsSeen[0] = true;
    while (!Pending.empty())
    {
        const unsigned Index = Pending.back();
        Pending.pop_back();
        const auto &Block = Blocks[Index];
        if (Block.End == BlockEnd::ForLoop)
            Edges[Index] = {Block.Next, Block.Target};
        else if (Block.End == BlockEnd::Branch)
            Edges[Index] = {Block.Target, Block.Next};
        else if (Block.End == BlockEnd::Jump)
            Edges[Index] = {Block.Next};
        for (unsigned Next : Edges[Index])
            if (!IsSeen[Next])
            {
                IsSeen[Next] = true;
                Pending.push_back(Next);
            }
    }
    return Edges;
}

JumpGraph ReadJumpGraph(FunctionState &Function)
{
    return JumpGraphReader(Function).Read();
}
}
