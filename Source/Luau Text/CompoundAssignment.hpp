#pragma once

#include <optional>
#include <string>

namespace Astra
{
struct CompoundValue
{
    std::string Operator;
    std::string Operand;
};

std::optional<CompoundValue> FindCompoundValue(const std::string &Target, const std::string &Value);
}
