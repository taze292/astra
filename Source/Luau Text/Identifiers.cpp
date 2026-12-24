#include "Identifiers.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace Astra
{
namespace
{
// Changing letters

bool IsUpper(char Character)
{
    return std::isupper(static_cast<unsigned char>(Character)) != 0;
}

bool IsLower(char Character)
{
    return std::islower(static_cast<unsigned char>(Character)) != 0;
}

char ToUpper(char Character)
{
    return char(std::toupper(static_cast<unsigned char>(Character)));
}

char ToLower(char Character)
{
    return char(std::tolower(static_cast<unsigned char>(Character)));
}

std::string ToCamelCase(std::string_view Text)
{
    std::string Result = ToPascalCase(Text);
    for (std::size_t Index = 0; Index < Result.size() && IsUpper(Result[Index]); ++Index)
    {
        bool StartsNextWord = Index > 0 && Index + 1 < Result.size() && IsLower(Result[Index + 1]);
        if (StartsNextWord)
            break;
        Result[Index] = ToLower(Result[Index]);
    }
    return Result;
}

std::string ToSnakeCase(std::string_view Text)
{
    std::string Result;
    auto StartWord = [&]
    {
        if (!Result.empty() && Result.back() != '_')
            Result += '_';
    };

    for (std::size_t Index = 0; Index < Text.size(); ++Index)
    {
        char Character = Text[Index];
        if (!IsLetterOrDigit(Character))
        {
            StartWord();
            continue;
        }

        if (Index > 0 && IsUpper(Character))
        {
            char Previous = Text[Index - 1];
            bool NextIsLower = Index + 1 < Text.size() && IsLower(Text[Index + 1]);
            if (IsLower(Previous) || IsDigit(Previous) || (IsUpper(Previous) && NextIsLower))
                StartWord();
        }
        Result += ToLower(Character);
    }

    while (!Result.empty() && Result.back() == '_')
        Result.pop_back();
    if (Result.empty())
        return "value";
    return IsDigit(Result.front()) ? "value_" + Result : Result;
}
}

// Checking names

bool IsLetterOrDigit(char Character)
{
    return std::isalnum(static_cast<unsigned char>(Character)) != 0;
}

bool IsDigit(char Character)
{
    return std::isdigit(static_cast<unsigned char>(Character)) != 0;
}

bool IsNameCharacter(char Character)
{
    return IsLetterOrDigit(Character) || Character == '_';
}

bool IsKeyword(std::string_view Text)
{
    static const std::set<std::string_view> Keywords = {
        "and",   "break", "do",  "else", "elseif", "end",    "false", "for",  "function", "if",    "in",
        "local", "nil",   "not", "or",   "repeat", "return", "then",  "true", "until",    "while",
    };
    return Keywords.contains(Text);
}

bool IsIdentifier(std::string_view Text)
{
    return !Text.empty() && !IsDigit(Text.front()) && !IsKeyword(Text) &&
           std::all_of(Text.begin(), Text.end(), IsNameCharacter);
}

bool IsNumberedName(std::string_view Text, std::string_view Prefix)
{
    if (!Text.starts_with(Prefix) || Text.size() == Prefix.size())
        return false;
    return std::all_of(Text.begin() + std::ptrdiff_t(Prefix.size()), Text.end(), IsDigit);
}

// Changing the style of a name

std::string ToPascalCase(std::string_view Text)
{
    const bool IsUpperSnakeCase =
        Text.find('_') != std::string_view::npos && std::none_of(Text.begin(), Text.end(), IsLower);
    std::string Result;
    bool StartsWord = true;
    for (char Character : Text)
    {
        if (!IsLetterOrDigit(Character))
        {
            StartsWord = true;
            continue;
        }
        if (StartsWord)
            Result += ToUpper(Character);
        else
            Result += IsUpperSnakeCase ? ToLower(Character) : Character;
        StartsWord = false;
    }

    if (Result.empty())
        return "Value";
    return IsDigit(Result.front()) ? "Value" + Result : Result;
}

std::string ToCase(std::string_view Text, VariableCase Casing)
{
    if (Casing == VariableCase::Preserve && IsIdentifier(Text))
        return std::string(Text);

    std::string Result;
    if (Casing == VariableCase::Snake)
        Result = ToSnakeCase(Text);
    else if (Casing == VariableCase::Camel)
        Result = ToCamelCase(Text);
    else
        Result = ToPascalCase(Text);

    if (!IsIdentifier(Result))
        Result += '_';
    return Result;
}
}
