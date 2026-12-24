#pragma once

#include <string>

namespace Astra
{
std::string SimplifyList(const std::string &Text, bool LastKeepsAllValues);

std::string SimplifyStatement(const std::string &Text);

std::string SimplifyCondition(const std::string &Text);

std::string SimplifyValue(const std::string &Text);

std::string ChoiceText(const std::string &Condition, const std::string &WhenTrue, const std::string &WhenFalse);

bool IsBooleanExpression(const std::string &Text);
}
