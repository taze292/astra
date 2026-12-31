#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Astra
{
// Tokens

enum class TokenKind : std::uint8_t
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
    std::uint32_t Begin;
    std::uint32_t End;
    std::string_view Text;
};

bool Tokenize(const std::string &Source, std::vector<Token> &Tokens);

// The tree

enum class Usage : std::uint8_t
{
    SingleValue,
    LastInList,
    Prefix,
    BinaryOperand,
    UnaryOperand
};

enum class NodeKind : std::uint8_t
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
    int Height = 1;
    std::uint32_t OpenParenthesis = 0;
    std::uint32_t CloseParenthesis = 0;
    std::uint32_t Begin = 0;
    std::uint32_t End = 0;
    std::string_view Operator;
    std::vector<std::pair<int, Usage>> Children;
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
