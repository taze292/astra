#include "CompoundAssignment.hpp"

#include "ExpressionParser.hpp"
#include "ExpressionText.hpp"

namespace Astra
{
std::optional<CompoundValue> FindCompoundValue(const std::string &Target, const std::string &Value)
{
    const std::string Text = RemoveOuterParentheses(Value);
    if (!Text.starts_with(Target))
        return std::nullopt;

    ExpressionParser Parser(Text);
    if (Parser.HasFailed())
        return std::nullopt;
    const int Root = Parser.ParseExpression();
    if (!Parser.IsComplete())
        return std::nullopt;

    const auto &Sum = Parser.Nodes[std::size_t(Root)];
    const bool IsArithmetic = Sum.Kind == NodeKind::Binary && Sum.Strength >= ConcatStrength;
    if (!IsArithmetic)
        return std::nullopt;
    const auto &Left = Parser.Nodes[std::size_t(Sum.Children[0].first)];
    const auto &Right = Parser.Nodes[std::size_t(Sum.Children[1].first)];
    if (Text.compare(Left.Begin, Left.End - Left.Begin, Target) != 0)
        return std::nullopt;
    return CompoundValue{std::string(Sum.Operator) + "=", Text.substr(Right.Begin, Right.End - Right.Begin)};
}
}
