#include "ExpressionSimplifier.hpp"

#include "ExpressionParser.hpp"
#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
// Removing parentheses

class ParenthesisRemover
{
public:
    ParenthesisRemover(const std::string &Source, const std::vector<ExpressionNode> &Nodes)
        : Source(Source), Nodes(Nodes)
    {
    }

    void Visit(int NodeId, Usage NodeUsage)
    {
        Visit(NodeId, {NodeUsage, {}, 0, false});
    }

    std::string Result()
    {
        std::ranges::sort(Removed);
        std::string Text;
        Text.reserve(Source.size());
        std::size_t Next = 0;
        for (std::size_t Index = 0; Index < Removed.size(); ++Index)
        {
            Text.append(Source, Next, Removed[Index] - Next);
            Next = Removed[Index] + 1;
            if (Index + 1 < Removed.size() && Removed[Index + 1] == Next)
                continue;
            const char Before = Text.empty() ? ' ' : Text.back();
            const char After = Next < Source.size() ? Source[Next] : ' ';
            if (WouldMerge(Before, After))
                Text += ' ';
        }
        Text.append(Source, Next);
        return Text;
    }

private:
    const std::string &Source;
    const std::vector<ExpressionNode> &Nodes;
    std::vector<std::size_t> Removed;

    struct Context
    {
        Usage NodeUsage;
        std::string_view ParentOperator;
        int ParentStrength;
        bool IsRightOperand;
    };

    void Visit(int NodeId, const Context &Where)
    {
        const auto &Node = Nodes[std::size_t(NodeId)];
        if (Node.Kind == NodeKind::Group)
        {
            int Inner = Node.Children[0].first;
            if (IsRemovable(Nodes[std::size_t(Inner)], Where))
            {
                Removed.push_back(Node.OpenParenthesis);
                Removed.push_back(Node.CloseParenthesis);
                Visit(Inner, Where);
            }
            else
                Visit(Inner, Usage::SingleValue);
            return;
        }

        for (std::size_t Index = 0; Index < Node.Children.size(); ++Index)
        {
            auto [Child, ChildUsage] = Node.Children[Index];
            Visit(Child, {ChildUsage, Node.Operator, Node.Strength, Index == 1});
        }
    }

    static bool IsRemovable(const ExpressionNode &Inner, const Context &Where)
    {
        switch (Where.NodeUsage)
        {
        case Usage::SingleValue:
            return true;
        case Usage::LastInList:
            return !Inner.IsMultiValue;
        case Usage::Prefix:
            return Inner.IsPrefixExpression;
        case Usage::UnaryOperand:
            return (Inner.Strength > UnaryStrength && Inner.Operator != "^") ||
                   (Where.ParentOperator == "not" && Inner.Operator == "not");
        case Usage::BinaryOperand:
            return IsOperandRemovable(Inner, Where);
        }
        return false;
    }

    static bool IsOperandRemovable(const ExpressionNode &Inner, const Context &Where)
    {
        if (Inner.Strength != Where.ParentStrength)
            return Inner.Strength > Where.ParentStrength;
        if (Inner.Kind != NodeKind::Binary)
            return false;

        if (Where.ParentStrength == ComparisonStrength)
            return false;
        if (Where.ParentStrength <= AndStrength && Inner.Operator == Where.ParentOperator)
            return true;
        bool GroupsToTheRight = Where.ParentOperator == ".." || Where.ParentOperator == "^";
        return Where.IsRightOperand == GroupsToTheRight;
    }

    static bool WouldMerge(char Before, char After)
    {
        auto IsWord = [](char Character)
        {
            return IsNameCharacter(Character) || Character == SymbolStart || Character == SymbolEnd;
        };
        return (IsWord(Before) && IsWord(After)) || (Before == '-' && After == '-') || (Before == '.' && After == '.');
    }
};

bool IsEquality(const ExpressionNode &Node)
{
    return Node.Kind == NodeKind::Binary && (Node.Operator == "==" || Node.Operator == "~=");
}

bool IsLogical(const ExpressionNode &Node)
{
    return Node.Kind == NodeKind::Binary && (Node.Operator == "and" || Node.Operator == "or");
}

bool IsNegation(const ExpressionNode &Node)
{
    return Node.Kind == NodeKind::Unary && Node.Operator == "not";
}

bool IsBooleanNode(const ExpressionParser &Parser, int NodeId)
{
    const auto &Node = Parser.Nodes[std::size_t(Parser.SkipGroups(NodeId))];
    if (IsNegation(Node))
        return true;
    if (IsLogical(Node))
        return IsBooleanNode(Parser, Node.Children[0].first) && IsBooleanNode(Parser, Node.Children[1].first);
    return Node.Kind == NodeKind::Binary && Node.Strength == ComparisonStrength;
}

// Rewriting conditions

class ConditionWriter
{
public:
    ConditionWriter(const std::string &Text, const ExpressionParser &Parser, bool KeepsValue)
        : Text(Text), Parser(Parser), KeepsValue(KeepsValue)
    {
    }

    std::string Write(int NodeId, bool Negated) const
    {
        NodeId = Parser.SkipGroups(NodeId);
        const auto &Node = NodeAt(NodeId);

        if (IsNegation(Node))
        {
            int Operand = Node.Children[0].first;
            if (KeepsValue && Negated && !IsBooleanNode(Parser, Operand))
                return "not not (" + Write(Operand, false) + ")";
            return Write(Operand, !Negated);
        }
        if (IsLogical(Node))
            return WriteLogical(NodeId, Negated);
        if (IsEquality(Node) && Negated)
        {
            const char *Opposite = Node.Operator == "==" ? " ~= " : " == ";
            return SourceOf(Node.Children[0].first) + Opposite + SourceOf(Node.Children[1].first);
        }

        std::string Result = SourceOf(NodeId);
        bool IsLess = Node.Kind == NodeKind::Binary && (Node.Operator == "<" || Node.Operator == "<=");
        if (IsLess && IsLiteral(Node.Children[0].first) && !IsLiteral(Node.Children[1].first))
        {
            const char *Swapped = Node.Operator == "<" ? " > " : " >= ";
            Result =
                "(" + SourceOf(Node.Children[1].first) + ")" + Swapped + "(" + SourceOf(Node.Children[0].first) + ")";
        }
        return Negated ? "not (" + Result + ")" : Result;
    }

private:
    const std::string &Text;
    const ExpressionParser &Parser;
    const bool KeepsValue;

    const ExpressionNode &NodeAt(int NodeId) const
    {
        return Parser.Nodes[std::size_t(NodeId)];
    }

    std::string SourceOf(int NodeId) const
    {
        const auto &Node = NodeAt(NodeId);
        return Text.substr(Node.Begin, Node.End - Node.Begin);
    }

    void CollectParts(int NodeId, std::string_view Operator, std::vector<int> &Parts) const
    {
        NodeId = Parser.SkipGroups(NodeId);
        const auto &Node = NodeAt(NodeId);
        if (Node.Kind != NodeKind::Binary || Node.Operator != Operator)
        {
            Parts.push_back(NodeId);
            return;
        }
        CollectParts(Node.Children[0].first, Operator, Parts);
        CollectParts(Node.Children[1].first, Operator, Parts);
    }

    std::string WriteLogical(int NodeId, bool Negated) const
    {
        const auto &Node = NodeAt(NodeId);
        std::vector<int> Parts;
        CollectParts(NodeId, Node.Operator, Parts);

        auto IsShorterNegated = [&](int Part)
        {
            return IsNegation(NodeAt(Part)) || IsEquality(NodeAt(Part));
        };
        auto IsNegative = [&](int Part)
        {
            return IsNegation(NodeAt(Part)) || (IsEquality(NodeAt(Part)) && NodeAt(Part).Operator == "~=");
        };
        auto ShorterCount = std::size_t(std::ranges::count_if(Parts, IsShorterNegated));
        auto NegativeCount = std::size_t(std::ranges::count_if(Parts, IsNegative));
        std::size_t LongerCount = Parts.size() - ShorterCount;
        if (Negated && ShorterCount < LongerCount && NegativeCount + 1 < LongerCount)
            return "not (" + Write(NodeId, false) + ")";

        std::vector<std::string> Texts;
        for (int Part : Parts)
            Texts.push_back("(" + Write(Part, Negated) + ")");
        bool JoinWithAnd = (Node.Operator == "and") != Negated;
        return Join(Texts, JoinWithAnd ? " and " : " or ");
    }

    bool IsLiteral(int NodeId) const
    {
        NodeId = Parser.SkipGroups(NodeId);
        if (NodeAt(NodeId).Kind == NodeKind::Unary && NodeAt(NodeId).Operator == "-")
            NodeId = Parser.SkipGroups(NodeAt(NodeId).Children[0].first);
        if (NodeAt(NodeId).Kind != NodeKind::Atom)
            return false;
        char First = Text[NodeAt(NodeId).Begin];
        return IsDigit(First) || First == '"' || First == '\'';
    }
};

std::string RewriteCondition(const std::string &Text, bool KeepsValue)
{
    ExpressionParser Parser(Text);
    if (Parser.HasFailed())
        return Text;
    int Root = Parser.ParseExpression();
    if (!Parser.IsComplete())
        return Text;
    return SimplifyList(ConditionWriter(Text, Parser, KeepsValue).Write(Root, false), false);
}
}

// Functions for other files

std::string SimplifyList(const std::string &Text, bool LastKeepsAllValues)
{
    ExpressionParser Parser(Text);
    if (Parser.HasFailed())
        return Text;
    auto Items = Parser.ParseList();
    if (!Parser.IsComplete())
        return Text;

    ParenthesisRemover Remover(Text, Parser.Nodes);
    for (int Item : Items)
    {
        bool IsLast = Item == Items.back();
        Remover.Visit(Item, LastKeepsAllValues && IsLast ? Usage::LastInList : Usage::SingleValue);
    }
    return Remover.Result();
}

std::string SimplifyStatement(const std::string &Text)
{
    ExpressionParser Parser(Text);
    if (Parser.HasFailed())
        return Text;
    auto Targets = Parser.ParseList();
    if (Parser.HasFailed())
        return Text;

    if (Parser.IsAtEnd())
    {
        if (Targets.size() != 1 || !Parser.Nodes[std::size_t(Targets[0])].IsMultiValue)
            return Text;
        ParenthesisRemover Remover(Text, Parser.Nodes);
        Remover.Visit(Targets[0], Usage::SingleValue);
        return Remover.Result();
    }

    constexpr std::string_view Assignments[] = {"=", "+=", "-=", "*=", "/=", "//=", "%=", "^=", "..="};
    if (std::ranges::none_of(Assignments, [&](std::string_view Symbol) { return Parser.Accept(Symbol); }))
        return Text;
    auto Values = Parser.ParseList();
    if (!Parser.IsComplete())
        return Text;

    ParenthesisRemover Remover(Text, Parser.Nodes);
    for (int Target : Targets)
        for (auto [Child, ChildUsage] : Parser.Nodes[std::size_t(Target)].Children)
            Remover.Visit(Child, ChildUsage);
    for (int Value : Values)
    {
        bool KeepsAllValues = Targets.size() > 1 && Value == Values.back();
        Remover.Visit(Value, KeepsAllValues ? Usage::LastInList : Usage::SingleValue);
    }
    return Remover.Result();
}

std::string SimplifyCondition(const std::string &Text)
{
    return RewriteCondition(Text, false);
}

std::string SimplifyValue(const std::string &Text)
{
    return RewriteCondition(Text, true);
}

std::string ChoiceText(const std::string &Condition, const std::string &WhenTrue, const std::string &WhenFalse)
{
    const std::string Test = SimplifyCondition(Condition);
    const std::string Else = RemoveOuterParentheses(WhenFalse);
    if (Else.starts_with("if "))
        return "if " + Test + " then " + WhenTrue + " elseif " + Else.substr(3);

    const std::string Opposite = Test.starts_with("not ") ? SimplifyCondition("not (" + Test + ")") : std::string();
    if (!Opposite.empty() && Test == "not " + Opposite)
        return ChoiceText(Opposite, WhenFalse, WhenTrue);
    return "if " + Test + " then " + WhenTrue + " else " + WhenFalse;
}

bool IsBooleanExpression(const std::string &Text)
{
    ExpressionParser Parser(Text);
    if (Parser.HasFailed())
        return false;
    int Root = Parser.ParseExpression();
    return Parser.IsComplete() && IsBooleanNode(Parser, Root);
}
}
