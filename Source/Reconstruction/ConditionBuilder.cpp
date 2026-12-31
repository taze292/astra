#include "ConditionBuilder.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace Astra
{
namespace
{
constexpr std::size_t MaxTests = 96;
constexpr std::size_t MaxConditionLength = 32768;
}

ConditionBuilder::ConditionBuilder(FunctionState &Function, InstructionTranslator &Translator, ValueBuilder &Values)
    : Function(Function), Translator(Translator), Values(Values), Proto(Function.Proto), Flow(Function.Flow)
{
}

// Reading the tests

std::optional<ConditionBuilder::Test> ConditionBuilder::ReadTest(unsigned Node, unsigned Limit,
                                                                 const std::vector<Test> &Earlier)
{
    const bool IsFirst = Earlier.empty();
    if (!IsFirst)
        for (unsigned Previous : Flow.Predecessors[Node])
            if (std::none_of(Earlier.begin(), Earlier.end(),
                             [&](const Test &Known) { return Known.LastNode == Previous; }))
                return std::nullopt;

    auto Code = Values.Read(Node, Limit, IsFirst);
    if (!Code || !Code->EndsWithTest)
        return std::nullopt;
    const auto &Jump = Proto.Instructions[Code->LastNode];
    unsigned Taken = Function.NodeAt(unsigned(Jump.JumpTarget()));
    unsigned Next = Code->LastNode + 1;
    if (!Values.IsUnusedAfter(*Code, Taken) || !Values.IsUnusedAfter(*Code, Next))
        return std::nullopt;

    JumpTest Found = Translator.ReadTest(Jump);
    auto Text = Values.Reduce(std::move(Code->Statements), Found.Text);
    if (!Text)
        return std::nullopt;
    return Test{Node, Code->LastNode, Found.JumpsWhenTrue ? Taken : Next, Found.JumpsWhenTrue ? Next : Taken,
                std::move(*Text)};
}

BranchTest ConditionBuilder::Build(unsigned Node, unsigned Limit)
{
    std::vector<Test> Tests;
    std::vector<CompleteTests> Complete;
    std::set<unsigned> Destinations{Node};
    while (Node < Limit && Tests.size() < MaxTests && Destinations.contains(Node))
    {
        auto Found = ReadTest(Node, Limit, Tests);
        if (!Found)
            break;
        Destinations.erase(Node);
        Destinations.insert({Found->WhenTrue, Found->WhenFalse});
        Node = Found->LastNode + 1;
        Tests.push_back(std::move(*Found));

        if (Destinations.size() > 2 || !Destinations.contains(Node))
            continue;
        unsigned Target = *Destinations.begin() == Node ? *Destinations.rbegin() : *Destinations.begin();
        Complete.push_back({Tests.size(), Target, Node});
    }

    for (; !Complete.empty(); Complete.pop_back())
    {
        const auto &Longest = Complete.back();
        auto Text = WriteTests(Tests, Longest);
        if (Text)
            return {std::move(*Text), int(Function.PcOf(Longest.Target)), Function.PcOf(Longest.Fallthrough),
                    Tests[Longest.Count - 1].LastNode};
    }
    throw StructureError("condition is too long");
}

// Tests with statements between them

unsigned ConditionBuilder::FindLastTest(int Target) const
{
    const auto Count = unsigned(Proto.Instructions.size());
    const int TargetNode = Target < 0 ? -1 : Proto.InstructionAt(unsigned(Target));
    if (TargetNode < 0)
        return Count;
    unsigned Last = 0;
    for (unsigned Source : Flow.Predecessors[unsigned(TargetNode)])
        Last = std::max(Last, Source);
    return Last;
}

std::optional<SeparatedTest> ConditionBuilder::FindSeparatedTest(unsigned FirstNode, int Target, unsigned Limit) const
{
    unsigned Node = FirstNode;
    const unsigned LastTest = FindLastTest(Target);
    while (Node < Limit)
    {
        if (Node > LastTest)
            return std::nullopt;
        const auto &Instr = Proto.Instructions[Node];
        if (IsConditionalJump(Instr.Op) && (Instr.JumpTarget() == Target || int(Instr.NextPc) == Target))
            break;
        int Next = Flow.PostDominators[Node];
        if (Next <= int(Node))
            return std::nullopt;
        Node = unsigned(Next);
    }
    if (Node >= Limit)
        return std::nullopt;

    for (unsigned Inside = FirstNode; Inside <= Node; ++Inside)
    {
        Function.Program.Budget.Spend(1 + Flow.Predecessors[Inside].size());
        for (unsigned Previous : Flow.Predecessors[Inside])
        {
            bool IsEntry = Inside == FirstNode && Previous + 1 == FirstNode;
            if (!IsEntry && (Previous < FirstNode || Previous >= Node))
                return std::nullopt;
        }
    }
    return SeparatedTest{FirstNode, Node, Proto.Instructions[Node].JumpTarget() != Target};
}

std::vector<SeparatedTest> ConditionBuilder::FindSeparatedTests(const BranchTest &First, unsigned Limit) const
{
    std::vector<SeparatedTest> Tests;
    unsigned Node = First.LastNode + 1;
    while (auto Next = FindSeparatedTest(Node, First.Target, Limit))
    {
        Tests.push_back(*Next);
        Node = Next->TestNode + 1;
        if (Next->IsInverted)
            break;
    }
    return Tests;
}

// Writing them as one condition

std::optional<std::string> ConditionBuilder::WriteTests(const std::vector<Test> &Tests,
                                                        const CompleteTests &Complete) const
{
    const Test &First = Tests.front();
    if (Complete.Count == 1)
        return First.WhenTrue == Complete.Target ? First.Text : "not (" + First.Text + ")";

    DecisionGraph Graph(Function.Program.Budget);
    const unsigned Taken = Graph.AddLiteral("true");
    const unsigned Skipped = Graph.AddLiteral("false");
    std::map<unsigned, unsigned> GraphNodes;
    auto ResultOf = [&](unsigned Node)
    {
        if (Node == Complete.Target)
            return Taken;
        return Node == Complete.Fallthrough ? Skipped : GraphNodes[Node];
    };
    for (std::size_t Index = 0; Index < Complete.Count; ++Index)
        GraphNodes[Tests[Index].FirstNode] = Graph.AddTest(Tests[Index].Text, true);
    for (std::size_t Index = 0; Index < Complete.Count; ++Index)
        Graph.SetResults(GraphNodes[Tests[Index].FirstNode], ResultOf(Tests[Index].WhenTrue),
                         ResultOf(Tests[Index].WhenFalse));

    auto Written = Graph.Write(GraphNodes[First.FirstNode], MaxConditionLength);
    if (!Written)
        return std::nullopt;
    return std::move(Written->Text);
}
}
