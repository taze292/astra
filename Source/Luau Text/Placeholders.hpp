#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Astra
{
inline constexpr char SymbolStart = '\x1f';
inline constexpr char SymbolEnd = '\x1e';
inline constexpr char LocatorStart = '\x1d';
inline constexpr char LocatorEnd = '\x1c';

std::string SymbolPlaceholder(unsigned SymbolId);

std::string LocatorPlaceholder(unsigned PrototypeId);

std::vector<unsigned> FindSymbols(const std::string &Text);

std::optional<unsigned> AsSymbol(const std::string &Text);

unsigned ParsePlaceholderNumber(std::string_view Digits);
}
