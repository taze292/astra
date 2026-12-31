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

unsigned ReadSymbol(std::string_view Text, std::size_t &Position);

template <typename Function> void ForEachSymbolIn(std::string_view Text, const Function &Visit)
{
    std::size_t Position = Text.find(SymbolStart);
    while (Position != std::string_view::npos)
    {
        Visit(ReadSymbol(Text, Position));
        Position = Text.find(SymbolStart, Position);
    }
}
}
