#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Astra
{
// Tokens

enum class TokenKind
{
    Name,
    Keyword,
    Number,
    String,
    Symbol,
    Function,
    EndOfText
};

struct Token
{
    TokenKind Kind;
    std::size_t Begin;
    std::size_t End;
    std::string_view Text;
};

bool Tokenize(const std::string &Source, std::vector<Token> &Tokens);

// The tree

enum class Usage
{
    SingleValue,
    LastInList,
    Prefix,
    BinaryOperand,
    UnaryOperand
};

enum class NodeKind
{
    Atom,
    Group,
    Binary,
    Unary,
    Suffixed,
    IfElse,
    Table
};

struct ExpressionNode
{
    NodeKind Kind = NodeKind::Atom;
    bool IsPrefixExpression = false;
    bool IsMultiValue = false;
    int Strength = 100;
    std::string_view Operator;
    std::size_t OpenParenthesis = 0;
    std::size_t CloseParenthesis = 0;
    std::vector<std::pair<int, Usage>> Children;
    int Height = 1;
    std::size_t Begin = 0;
    std::size_t End = 0;
};

// Strength of the operators

inline constexpr int OrStrength = 1;
inline constexpr int AndStrength = 2;
inline constexpr int ComparisonStrength = 3;
inline constexpr int ConcatStrength = 4;
inline constexpr int AddStrength = 5;
inline constexpr int MultiplyStrength = 6;
inline constexpr int UnaryStrength = 7;
inline constexpr int PowerStrength = 8;

// The parser

class ExpressionParser
{
public:
    explicit ExpressionParser(const std::string &Source);

    std::vector<ExpressionNode> Nodes;

    int ParseExpression(int MinimumStrength = 0);

    std::vector<int> ParseList();

    bool Accept(std::string_view Text);

    bool HasFailed() const
    {
        return Failed;
    }

    bool IsAtEnd() const;

    bool IsComplete() const
    {
        return !Failed && IsAtEnd();
    }

    int SkipGroups(int Node) const;

private:
    std::vector<Token> Tokens;
    std::size_t Position = 0;
    int Depth = 0;
    bool Failed = false;

    bool IsNext(std::string_view Text) const;
    void Expect(std::string_view Text);
    void ExpectName();
    int AddNode(ExpressionNode Node, std::size_t FirstToken);
    int Fail();

    int ParseSimple();
    int ParseIfElse();
    int ParseTable();
    int ParsePrimary();
    int ParseSuffixed();
    int ParseCall(int Callee, std::size_t FirstToken);
};
}
