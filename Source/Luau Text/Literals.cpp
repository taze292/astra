#include "Literals.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <utility>

namespace Astra
{
namespace
{
// Letters outside of ASCII

struct Letter
{
    std::uint32_t Code = 0;
    std::size_t Length = 0;
};

Letter ReadLetter(std::string_view Text, std::size_t Start)
{
    const auto First = static_cast<unsigned char>(Text[Start]);
    if (First < 0x80)
        return {First, 1};
    const std::size_t Length = First >= 0xF0 ? 4 : First >= 0xE0 ? 3 : 2;
    if (First < 0xC2 || First > 0xF4 || Start + Length > Text.size())
        return {};

    std::uint32_t Code = First & (0xFFu >> (Length + 1));
    for (std::size_t Index = 1; Index < Length; ++Index)
    {
        const auto Next = static_cast<unsigned char>(Text[Start + Index]);
        if ((Next & 0xC0) != 0x80)
            return {};
        Code = Code << 6 | (Next & 0x3Fu);
    }
    const bool IsTooLong = (Length == 3 && Code < 0x800) || (Length == 4 && Code < 0x10000);
    const bool IsInvalid = IsTooLong || (Code >= 0xD800 && Code <= 0xDFFF) || Code > 0x10FFFF;
    return IsInvalid ? Letter{} : Letter{Code, Length};
}

bool IsUtf8(std::string_view Text)
{
    for (std::size_t Index = 0; Index < Text.size();)
    {
        const std::size_t Length = ReadLetter(Text, Index).Length;
        if (Length == 0)
            return false;
        Index += Length;
    }
    return true;
}

bool IsVisible(std::uint32_t Code)
{
    constexpr std::pair<std::uint32_t, std::uint32_t> Hidden[] = {
        {0x00, 0xA0},     {0xAD, 0xAD},     {0x034F, 0x034F}, {0x061C, 0x061C}, {0x115F, 0x1160}, {0x17B4, 0x17B5},
        {0x180B, 0x180F}, {0x2000, 0x200F}, {0x2028, 0x202F}, {0x205F, 0x206F}, {0x3000, 0x3000}, {0x3164, 0x3164},
        {0xE000, 0xF8FF}, {0xFE00, 0xFE0E}, {0xFEFF, 0xFEFF}, {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFFF}, {0xE0000, 0x10FFFF}};
    return std::ranges::none_of(Hidden, [&](auto Range) { return Code >= Range.first && Code <= Range.second; });
}
}

// Writing strings and numbers

std::string QuoteString(std::string_view Text)
{
    const bool IsReadable = IsUtf8(Text);
    std::string Result = "\"";

    for (std::size_t Index = 0; Index < Text.size(); ++Index)
    {
        const auto Character = static_cast<unsigned char>(Text[Index]);
        if (Character >= 0x80 && IsReadable)
        {
            const Letter Current = ReadLetter(Text, Index);
            if (IsVisible(Current.Code))
            {
                Result += Text.substr(Index, Current.Length);
                Index += Current.Length - 1;
                continue;
            }
        }
        if (Character == '\\' || Character == '"')
        {
            Result += '\\';
            Result += char(Character);
        }
        else if (Character == '\n')
            Result += "\\n";
        else if (Character == '\r')
            Result += "\\r";
        else if (Character == '\t')
            Result += "\\t";
        else if (Character < 32 || Character >= 127)
        {
            Result += '\\';
            Result += char('0' + Character / 100);
            Result += char('0' + (Character / 10) % 10);
            Result += char('0' + Character % 10);
        }
        else
            Result += char(Character);
    }

    return Result + '"';
}

std::string FormatNumber(double Value, bool SinglePrecision)
{
    if (std::isnan(Value))
        return "(0 / 0)";
    if (std::isinf(Value))
        return Value < 0 ? "-math.huge" : "math.huge";
    if (Value == 0 && std::signbit(Value))
        return "-0.0";

    auto Format = [&](char *First, char *Last, std::chars_format Style)
    {
        auto Result = SinglePrecision ? std::to_chars(First, Last, float(Value), Style)
                                      : std::to_chars(First, Last, Value, Style);
        if (Result.ec != std::errc{})
            return std::string_view();
        return std::string_view(First, std::size_t(Result.ptr - First));
    };

    char DecimalBuffer[512];
    char ExponentBuffer[64];
    auto Decimal = Format(DecimalBuffer, DecimalBuffer + sizeof(DecimalBuffer), std::chars_format::fixed);
    auto Exponent = Format(ExponentBuffer, ExponentBuffer + sizeof(ExponentBuffer), std::chars_format::scientific);

    bool UseDecimal = !Decimal.empty() && (Exponent.empty() || Decimal.size() <= Exponent.size() + 4);
    return std::string(UseDecimal ? Decimal : Exponent);
}
}
