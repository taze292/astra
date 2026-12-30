#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace Astra
{
inline constexpr unsigned MaxInlineNesting = 40;

void ReplaceAll(std::string &Text, const std::string &From, const std::string &To);
std::string Join(const std::vector<std::string> &Items, const std::string &Separator = ", ");

unsigned CountOccurrences(const std::string &Text, const std::string &Needle, unsigned Limit);

std::size_t FindStringEnd(const std::string &Text, std::size_t Start);

std::size_t FindLongBracketEnd(const std::string &Text, std::size_t Start);

std::size_t FindCommentEnd(const std::string &Text, std::size_t Start);

std::size_t FindClosingBracket(const std::string &Text, std::size_t Start);

unsigned NestingDepth(const std::string &Text);

bool IsLiteral(const std::string &Text);

bool IsFunctionValue(const std::string &Text);

bool CanBeExtended(const std::string &Text);
std::string NameClass(const std::string &Text, const std::string &Name);

bool IsPrefixExpression(const std::string &Text);

bool IsMultiValueExpression(const std::string &Text);

bool IsMultiValuePosition(const std::string &Text, std::size_t Begin, std::size_t End, bool AtEndOfText);

bool IsIndexedOrCalled(const std::string &Text, std::size_t End);

std::string ParenthesizeFor(const std::string &Value, const std::string &Text, std::size_t End);

std::string LimitToOneValue(const std::string &Text);

std::string RemoveOuterParentheses(std::string Text);

std::string RemovePrefixParentheses(std::string Text);

std::string NegateCondition(std::string Text);

std::string CleanCondition(std::string Text);

std::vector<std::string> SplitAtOperator(const std::string &Text, const std::string &Operator);

std::string FormatCondition(std::string Text, unsigned ParentPrecedence = 0);
}
