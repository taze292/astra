#include "ExpressionParser.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr int MaxHeight = 128;

int BinaryStrength(std::string_view Operator)
{
    if (Operator == "or")
        return OrStrength;
    if (Operator == "and")
        return AndStrength;
    if (Operator == "<" || Operator == ">" || Operator == "<=" || Operator == ">=" || Operator == "~=" ||
        Operator == "==")
        return ComparisonStrength;
    if (Operator == "..")
        return ConcatStrength;
    if (Operator == "+" || Operator == "-")
        return AddStrength;
    if (Operator == "*" || Operator == "/" || Operator == "//" || Operator == "%")
        return MultiplyStrength;
    if (Operator == "^")
        return PowerStrength;
    return 0;
}
}

ExpressionParser::ExpressionParser(const std::string &Source)
{
    if (Source.empty() || !Tokenize(Source, Tokens))
    {
        Failed = true;
        Tokens = {{TokenKind::EndOfText, 0, 0, {}}};
    }
}

// Moving through the tokens

bool ExpressionParser::IsAtEnd() const
{
    return Tokens[Position].Kind == TokenKind::EndOfText;
}

int ExpressionParser::SkipGroups(int Node) const
{
    while (Nodes[std::size_t(Node)].Kind == NodeKind::Group)
        Node = Nodes[std::size_t(Node)].Children[0].first;
    return Node;
}

bool ExpressionParser::IsNext(std::string_view Text) const
{
    const auto &Next = Tokens[Position];
    return (Next.Kind == TokenKind::Symbol || Next.Kind == TokenKind::Keyword) && Next.Text == Text;
}

bool ExpressionParser::Accept(std::string_view Text)
{
    if (!IsNext(Text))
        return false;
    ++Position;
    return true;
}

void ExpressionParser::Expect(std::string_view Text)
{
    if (!Accept(Text))
        Failed = true;
}

void ExpressionParser::ExpectName()
{
    if (Tokens[Position].Kind == TokenKind::Name)
        ++Position;
    else
        Failed = true;
}

// Building the tree

int ExpressionParser::AddNode(ExpressionNode Node, std::size_t FirstToken)
{
    for (const auto &[Child, ChildUsage] : Node.Children)
        Node.Height = std::max(Node.Height, Nodes[std::size_t(Child)].Height + 1);
    if (Node.Height > MaxHeight)
        Failed = true;

    Node.Begin = Tokens[FirstToken].Begin;
    Node.End = Position ? Tokens[Position - 1].End : Node.Begin;
    Nodes.push_back(std::move(Node));
    return int(Nodes.size() - 1);
}

int ExpressionParser::Fail()
{
    Failed = true;
    return AddNode({}, Position);
}

// The kinds of expressions

int ExpressionParser::ParseExpression(int MinimumStrength)
{
    struct DepthGuard
    {
        int &Depth;

        ~DepthGuard()
        {
            --Depth;
        }
    } Guard{++Depth};

    if (Depth > MaxHeight)
        return Fail();

    std::size_t FirstToken = Position;
    int Left;
    if (IsNext("not") || IsNext("-") || IsNext("#"))
    {
        ExpressionNode Unary;
        Unary.Kind = NodeKind::Unary;
        Unary.Strength = UnaryStrength;
        Unary.Operator = Tokens[Position++].Text;
        Unary.Children = {{ParseExpression(UnaryStrength), Usage::UnaryOperand}};
        Left = AddNode(std::move(Unary), FirstToken);
    }
    else
        Left = ParseSimple();

    while (!Failed)
    {
        std::string_view Operator = Tokens[Position].Text;
        int Strength = IsNext(Operator) ? BinaryStrength(Operator) : 0;
        if (!Strength || Strength <= MinimumStrength)
            break;
        ++Position;

        bool IsRightAssociative = Operator == ".." || Operator == "^";
        int Right = ParseExpression(IsRightAssociative ? Strength - 1 : Strength);

        ExpressionNode Binary;
        Binary.Kind = NodeKind::Binary;
        Binary.Strength = Strength;
        Binary.Operator = Operator;
        Binary.Children = {{Left, Usage::BinaryOperand}, {Right, Usage::BinaryOperand}};
        Left = AddNode(std::move(Binary), FirstToken);
    }
    return Left;
}

std::vector<int> ExpressionParser::ParseList()
{
    std::vector<int> Items{ParseExpression()};
    while (!Failed && Accept(","))
        Items.push_back(ParseExpression());
    return Items;
}

int ExpressionParser::ParseSimple()
{
    std::size_t FirstToken = Position;
    TokenKind Kind = Tokens[Position].Kind;
    if (Kind == TokenKind::Number || Kind == TokenKind::String || Kind == TokenKind::Function || IsNext("nil") ||
        IsNext("true") || IsNext("false"))
    {
        ++Position;
        return AddNode({}, FirstToken);
    }
    if (Accept("..."))
    {
        ExpressionNode Vararg;
        Vararg.IsMultiValue = true;
        return AddNode(std::move(Vararg), FirstToken);
    }
    if (IsNext("{"))
        return ParseTable();
    if (IsNext("if"))
        return ParseIfElse();
    return ParseSuffixed();
}

int ExpressionParser::ParseIfElse()
{
    std::size_t FirstToken = Position;
    ExpressionNode Node;
    Node.Kind = NodeKind::IfElse;
    Node.Strength = 0;

    auto ParseChild = [&]
    {
        Node.Children.emplace_back(ParseExpression(), Usage::SingleValue);
    };

    Expect("if");
    do
    {
        ParseChild();
        Expect("then");
        ParseChild();
    } while (!Failed && Accept("elseif"));
    Expect("else");
    ParseChild();
    return AddNode(std::move(Node), FirstToken);
}

int ExpressionParser::ParseTable()
{
    std::size_t FirstToken = Position;
    ExpressionNode Node;
    Node.Kind = NodeKind::Table;

    Expect("{");
    while (!Failed && !IsNext("}"))
    {
        bool HasKey = true;
        bool IsNamedField = Tokens[Position].Kind == TokenKind::Name &&
                            Tokens[Position + 1].Kind == TokenKind::Symbol && Tokens[Position + 1].Text == "=";
        if (Accept("["))
        {
            Node.Children.emplace_back(ParseExpression(), Usage::SingleValue);
            Expect("]");
            Expect("=");
        }
        else if (IsNamedField)
            Position += 2;
        else
            HasKey = false;

        int Value = ParseExpression();
        bool HasSeparator = IsNext(",") || IsNext(";");
        bool IsLast = !HasSeparator || Tokens[Position + 1].Text == "}";
        Node.Children.emplace_back(Value, IsLast && !HasKey ? Usage::LastInList : Usage::SingleValue);
        if (!Accept(",") && !Accept(";"))
            break;
    }
    Expect("}");
    return AddNode(std::move(Node), FirstToken);
}

int ExpressionParser::ParsePrimary()
{
    std::size_t FirstToken = Position;
    ExpressionNode Node;
    Node.IsPrefixExpression = true;

    if (Tokens[Position].Kind == TokenKind::Name)
    {
        ++Position;
        return AddNode(std::move(Node), FirstToken);
    }
    if (!Accept("("))
        return Fail();

    Node.Kind = NodeKind::Group;
    Node.OpenParenthesis = Tokens[FirstToken].Begin;
    Node.Children = {{ParseExpression(), Usage::SingleValue}};
    Node.CloseParenthesis = Tokens[Position].Begin;
    if (!Accept(")"))
        return Fail();
    return AddNode(std::move(Node), FirstToken);
}

int ExpressionParser::ParseSuffixed()
{
    std::size_t FirstToken = Position;
    int Base = ParsePrimary();
    while (!Failed)
    {
        ExpressionNode Node;
        Node.Kind = NodeKind::Suffixed;
        Node.IsPrefixExpression = true;
        Node.Children = {{Base, Usage::Prefix}};

        if (Accept("."))
        {
            ExpectName();
            Base = AddNode(std::move(Node), FirstToken);
        }
        else if (Accept("["))
        {
            Node.Children.emplace_back(ParseExpression(), Usage::SingleValue);
            Expect("]");
            Base = AddNode(std::move(Node), FirstToken);
        }
        else if (IsNext(":") || IsNext("("))
            Base = ParseCall(Base, FirstToken);
        else
            break;
    }
    return Base;
}

int ExpressionParser::ParseCall(int Callee, std::size_t FirstToken)
{
    ExpressionNode Node;
    Node.Kind = NodeKind::Suffixed;
    Node.IsPrefixExpression = true;
    Node.IsMultiValue = true;
    Node.Children = {{Callee, Usage::Prefix}};

    if (Accept(":"))
        ExpectName();
    Expect("(");
    if (!Failed && !IsNext(")"))
    {
        auto Arguments = ParseList();
        for (int Argument : Arguments)
            Node.Children.emplace_back(Argument, Usage::SingleValue);
        Node.Children.back().second = Usage::LastInList;
    }
    Expect(")");
    return AddNode(std::move(Node), FirstToken);
}
}
