#include "Placeholders.hpp"

#include "Astra/Decompiler.hpp"

#include <charconv>

namespace Astra
{
std::string SymbolPlaceholder(unsigned SymbolId)
{
    return SymbolStart + std::to_string(SymbolId) + SymbolEnd;
}

std::string LocatorPlaceholder(unsigned PrototypeId)
{
    return LocatorStart + std::to_string(PrototypeId) + LocatorEnd;
}

std::vector<unsigned> FindSymbols(const std::string &Text)
{
    std::vector<unsigned> Result;
    std::size_t Start = Text.find(SymbolStart);
    while (Start != std::string::npos)
    {
        std::size_t End = Text.find(SymbolEnd, Start);
        if (End == std::string::npos)
            throw Error("Internal: unterminated source symbol");
        Result.push_back(ParsePlaceholderNumber(std::string_view(Text).substr(Start + 1, End - Start - 1)));
        Start = Text.find(SymbolStart, End + 1);
    }
    return Result;
}

std::optional<unsigned> AsSymbol(const std::string &Text)
{
    if (!Text.starts_with(SymbolStart) || Text.find(SymbolEnd) != Text.size() - 1)
        return std::nullopt;
    return ParsePlaceholderNumber(std::string_view(Text).substr(1, Text.size() - 2));
}

unsigned ParsePlaceholderNumber(std::string_view Digits)
{
    unsigned Number = 0;
    const char *DigitsEnd = Digits.data() + Digits.size();
    auto [ParsedEnd, Problem] = std::from_chars(Digits.data(), DigitsEnd, Number);
    if (Problem != std::errc{} || ParsedEnd != DigitsEnd)
        throw Error("Internal: invalid source placeholder");
    return Number;
}
}
