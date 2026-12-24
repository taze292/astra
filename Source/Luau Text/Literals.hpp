#pragma once

#include <string>
#include <string_view>

namespace Astra
{
std::string QuoteString(std::string_view Text);

std::string FormatNumber(double Value, bool SinglePrecision = false);
}
