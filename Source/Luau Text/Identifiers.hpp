#pragma once

#include "Astra/Decompiler.hpp"

#include <string>
#include <string_view>

namespace Astra
{
constexpr bool IsDigit(char Character)
{
    return Character >= '0' && Character <= '9';
}

constexpr bool IsLetterOrDigit(char Character)
{
    const char Lower = char(Character | 0x20);
    return IsDigit(Character) || (Lower >= 'a' && Lower <= 'z');
}

constexpr bool IsNameCharacter(char Character)
{
    return IsLetterOrDigit(Character) || Character == '_';
}

bool IsKeyword(std::string_view Text);

bool IsIdentifier(std::string_view Text);

bool IsNumberedName(std::string_view Text, std::string_view Prefix);

std::string ToPascalCase(std::string_view Text);

std::string ToCase(std::string_view Text, VariableCase Casing);
}
