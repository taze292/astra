#include "DecisionGraph.hpp"

#include "ExpressionSimplifier.hpp"
#include "ExpressionText.hpp"

namespace Astra
{
namespace
{
std::string Group(const std::string &Text)
{
    return "(" + Text + ")";
}

bool IsTruthyLiteral(const std::string &Text)
{
    return IsLiteral(Text) && Text != "nil" && Text != "false";
}
}

// Building the graph

unsigned DecisionGraph::AddTest(std::string Text, bool IsBoolean)
{
    Node Test;
    Test.Text = std::move(Text);
    Test.IsTest = true;
    Test.IsTrueOrFalsy = IsBoolean;
    Test.IsFalseOrTruthy = IsBoolean;
    Nodes.push_back(std::move(Test));
    return unsigned(Nodes.size() - 1);
}

unsigned DecisionGraph::AddValue(std::string Text)
{
    Node Value;
    Value.Text = std::move(Text);
    Nodes.push_back(std::move(Value));
    return unsigned(Nodes.size() - 1);
}

unsigned DecisionGraph::AddLiteral(const std::string &Text)
{
    for (unsigned Index = 1; Index < Nodes.size(); ++Index)
        if (Nodes[Index].IsLiteral && Nodes[Index].Text == Text)
            return Index;
    unsigned Index = AddValue(Text);
    Nodes[Index].IsLiteral = true;
    return Index;
}

void DecisionGraph::SetResults(unsigned Test, unsigned WhenTrue, unsigned WhenFalse)
{
    Nodes[Test].WhenTrue = WhenTrue;
    Nodes[Test].WhenFalse = WhenFalse;
}

void DecisionGraph::CountReferences(unsigned First)
{
    std::vector<unsigned> Pending{First};
    while (!Pending.empty())
    {
        unsigned Current = Pending.back();
        Pending.pop_back();
        if (++Nodes[Current].References > 1 || !Nodes[Current].IsTest)
            continue;
        Pending.push_back(Nodes[Current].WhenTrue);
        Pending.push_back(Nodes[Current].WhenFalse);
    }
}

// Merging two tests

bool DecisionGraph::IsTestedValue(const Node &Test, unsigned Value, bool IsTrue) const
{
    if (Value == TestedValue)
        return true;
    const bool IsKnown = IsTrue ? Test.IsTrueOrFalsy : Test.IsFalseOrTruthy;
    return IsKnown && Nodes[Value].IsLiteral && Nodes[Value].Text == (IsTrue ? "true" : "false");
}

bool DecisionGraph::IsSameResult(const Node &First, const Node &Second, bool IsTrue) const
{
    unsigned Left = IsTrue ? First.WhenTrue : First.WhenFalse;
    unsigned Right = IsTrue ? Second.WhenTrue : Second.WhenFalse;
    return (Left == Right && Left != TestedValue) ||
           (IsTestedValue(First, Left, IsTrue) && IsTestedValue(Second, Right, IsTrue));
}

bool DecisionGraph::MergeNext(unsigned Current)
{
    const Node &Test = Nodes[Current];
    auto CanMerge = [&](unsigned Next)
    {
        return Nodes[Next].IsTest && Nodes[Next].References == 1;
    };

    Node Inverted = Test;
    Inverted.IsTrueOrFalsy = true;
    Inverted.IsFalseOrTruthy = true;
    std::swap(Inverted.WhenTrue, Inverted.WhenFalse);
    bool CanInvert = Test.WhenTrue != TestedValue && Test.WhenFalse != TestedValue;

    if (unsigned Next = Test.WhenFalse; CanMerge(Next))
    {
        if (IsSameResult(Test, Nodes[Next], true))
        {
            Merge(Current, Next, " or ", false);
            return true;
        }
        if (CanInvert && IsSameResult(Inverted, Nodes[Next], false))
        {
            Merge(Current, Next, " and ", true);
            return true;
        }
    }
    if (unsigned Next = Test.WhenTrue; CanMerge(Next))
    {
        if (IsSameResult(Test, Nodes[Next], false))
        {
            Merge(Current, Next, " and ", false);
            return true;
        }
        if (CanInvert && IsSameResult(Inverted, Nodes[Next], true))
        {
            Merge(Current, Next, " or ", true);
            return true;
        }
    }
    return false;
}

void DecisionGraph::Merge(unsigned Current, unsigned Next, const char *Operator, bool IsInverted)
{
    Node &Test = Nodes[Current];
    Node &Other = Nodes[Next];
    if (IsInverted)
        std::swap(Test.WhenTrue, Test.WhenFalse);
    unsigned Shared = Test.WhenTrue == Next ? Test.WhenFalse : Test.WhenTrue;
    --Nodes[Shared].References;

    bool IsEqualResult = Test.WhenTrue == Next ? Shared == Other.WhenFalse : Shared == Other.WhenTrue;
    Test.Text = (IsInverted ? "not " : "") + Group(Test.Text) + Operator + Group(Other.Text);
    const bool IsAnd = Test.WhenTrue == Next;
    Test.IsTrueOrFalsy = Other.IsTrueOrFalsy && (IsAnd || IsInverted || Test.IsTrueOrFalsy);
    Test.IsFalseOrTruthy = Other.IsFalseOrTruthy && (!IsAnd || IsInverted || Test.IsFalseOrTruthy);
    if (IsAnd)
    {
        Test.WhenTrue = Other.WhenTrue;
        Test.WhenFalse = IsEqualResult ? Other.WhenFalse : TestedValue;
    }
    else
    {
        Test.WhenTrue = IsEqualResult ? Other.WhenTrue : TestedValue;
        Test.WhenFalse = Other.WhenFalse;
    }
    Other.References = 0;
    Budget.Spend(1 + Test.Text.size() / 64);
}

// Writing a test and its results as one value

bool DecisionGraph::CanWriteValue(const Node &Test, bool AllowCopies) const
{
    for (unsigned Value : {Test.WhenTrue, Test.WhenFalse})
    {
        const Node &Used = Nodes[Value];
        if (Used.IsTest)
            return false;
        bool IsCopied = Value != TestedValue && !Used.IsLiteral && Used.References > 1;
        if (IsCopied && !AllowCopies)
            return false;
    }
    return true;
}

std::string DecisionGraph::ValueText(const Node &Test)
{
    const std::string &Value = Test.Text;
    const std::string &First = Nodes[Test.WhenTrue].Text;
    const std::string &Second = Nodes[Test.WhenFalse].Text;
    const bool KeepsTrue = IsTestedValue(Test, Test.WhenTrue, true);
    const bool KeepsFalse = IsTestedValue(Test, Test.WhenFalse, false);
    const bool IsFalseWhenTrue = Test.WhenTrue != TestedValue && First == "false";
    const bool IsTrueWhenFalse = Test.WhenFalse != TestedValue && Second == "true";

    if (KeepsTrue && KeepsFalse)
        return Value;
    if (IsFalseWhenTrue && IsTrueWhenFalse)
        return "not " + Group(Value);
    if (KeepsTrue)
        return Group(Value) + " or " + Group(Second);
    if (KeepsFalse)
        return Group(Value) + " and " + Group(First);
    if (First == "true" && Second == "false")
        return "not not " + Group(Value);
    if (IsFalseWhenTrue)
        return "not " + Group(Value) + " and " + Group(Second);
    if (IsTrueWhenFalse)
        return "not " + Group(Value) + " or " + Group(First);
    if (IsTruthyLiteral(First))
        return Group(Value) + " and " + Group(First) + " or " + Group(Second);
    Result.HasChoice = true;
    return ChoiceText(Value, First, Second);
}

void DecisionGraph::TurnIntoValue(unsigned Current)
{
    Node &Test = Nodes[Current];
    for (unsigned Value : {Test.WhenTrue, Test.WhenFalse})
        Result.HasCopies |= Value != TestedValue && !Nodes[Value].IsLiteral && Nodes[Value].References > 1;
    Test.Text = ValueText(Test);
    Test.IsTest = false;
    Budget.Spend(1 + Test.Text.size() / 64);
}

std::optional<DecisionResult> DecisionGraph::Write(unsigned First, std::size_t MaxLength)
{
    CountReferences(First);
    while (Nodes[First].IsTest)
    {
        for (unsigned Current = unsigned(Nodes.size()); Current-- > 1;)
            while (Nodes[Current].IsTest && Nodes[Current].References && MergeNext(Current))
                ;

        unsigned Finished = 0;
        for (bool AllowCopies : {false, true})
            for (unsigned Current = unsigned(Nodes.size()); Current-- > 1 && !Finished;)
                if (Nodes[Current].IsTest && Nodes[Current].References && CanWriteValue(Nodes[Current], AllowCopies))
                    Finished = Current;
        if (!Finished)
            return std::nullopt;
        TurnIntoValue(Finished);
        if (Nodes[Finished].Text.size() > MaxLength)
            return std::nullopt;
    }
    Result.Text = Nodes[First].Text;
    return Result;
}
}
