#include "Placeholders.hpp"

#include "Astra/Decompiler.hpp"

#include <charconv>

namespace Astra
{
namespace
{
std::string MakePlaceholder(char Start, unsigned Id, char End)
{
    constexpr std::size_t MaxDigits = 10;
    char Text[MaxDigits + 2];
    Text[0] = Start;
    char *Last = std::to_chars(Text + 1, Text + 1 + MaxDigits, Id).ptr;
    *Last = End;
    return std::string(Text, Last + 1);
}
}

std::string SymbolPlaceholder(unsigned SymbolId)
{
    return MakePlaceholder(SymbolStart, SymbolId, SymbolEnd);
}

std::string LocatorPlaceholder(unsigned PrototypeId)
{
    return MakePlaceholder(LocatorStart, PrototypeId, LocatorEnd);
}

std::vector<unsigned> FindSymbols(const std::string &Text)
{
    std::vector<unsigned> Result;
    ForEachSymbolIn(Text, [&](unsigned SymbolId) { Result.push_back(SymbolId); });
    return Result;
}

unsigned ReadSymbol(std::string_view Text, std::size_t &Position)
{
    constexpr std::size_t SafeDigits = 9;
    const std::size_t Start = Position + 1;
    unsigned Number = 0;
    std::size_t End = Start;
    for (; End < Text.size() && End - Start < SafeDigits && Text[End] >= '0' && Text[End] <= '9'; ++End)
        Number = Number * 10 + unsigned(Text[End] - '0');
    if (End == Start || End == Text.size() || Text[End] != SymbolEnd)
    {
        End = Text.find(SymbolEnd, Start);
        if (End == std::string_view::npos)
            throw Error("Internal: unterminated source symbol");
        Number = ParsePlaceholderNumber(Text.substr(Start, End - Start));
    }
    Position = End + 1;
    return Number;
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
