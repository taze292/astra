#include "InterpolatedStrings.hpp"

#include "ExpressionText.hpp"

#include <optional>
#include <string_view>

namespace Astra
{
namespace
{
constexpr std::string_view FormatCall = "):format(";

// Writing one string

std::optional<std::string> WriteInterpolated(const std::string &Quoted, const std::vector<std::string> &Values)
{
    std::string Result = "`";
    std::size_t NextValue = 0;
    for (std::size_t Index = 1; Index + 1 < Quoted.size(); ++Index)
    {
        const char Character = Quoted[Index];
        const char Next = Quoted[Index + 1];
        if (Character == '\\')
        {
            Result += Next == '"' ? std::string("\"") : std::string{'\\', Next};
            ++Index;
        }
        else if (Character == '%')
        {
            if (Next == '%')
                Result += '%';
            else if (Next == '*' && NextValue < Values.size())
                Result += "{" + Values[NextValue++] + "}";
            else
                return std::nullopt;
            ++Index;
        }
        else
        {
            if (Character == '`' || Character == '{')
                Result += '\\';
            Result += Character;
        }
    }
    if (Values.empty() || NextValue != Values.size())
        return std::nullopt;
    return Result + "`";
}

std::optional<std::vector<std::string>> ReadValues(const std::string &Arguments)
{
    auto Values = SplitAtOperator(Arguments, ", ");
    if (IsMultiValueExpression(Values.back()))
        return std::nullopt;
    for (auto &Value : Values)
    {
        Value = RestoreInterpolatedStrings(RemoveOuterParentheses(Value));
        if (Value.starts_with('{'))
            Value = " " + Value;
    }
    return Values;
}

// Finding the strings

bool StartsLine(const std::string &Source, std::size_t Position)
{
    const std::size_t Before = Source.find_last_not_of(" \t", Position == 0 ? 0 : Position - 1);
    return Position == 0 || Before == std::string::npos || Source[Before] == '\n';
}

bool IsIndexed(const std::string &Source, std::size_t End)
{
    if (End >= Source.size())
        return false;
    const bool IsConcat = Source.compare(End, 2, "..") == 0;
    return !IsConcat && std::string_view(".:[(").find(Source[End]) != std::string_view::npos;
}

struct Interpolation
{
    std::string Text;
    std::size_t End;
};

std::optional<Interpolation> FindInterpolation(const std::string &Source, std::size_t Open)
{
    if (Source.compare(Open, 2, "(\"") != 0 || StartsLine(Source, Open))
        return std::nullopt;
    const std::size_t StringEnd = FindStringEnd(Source, Open + 1);
    if (StringEnd >= Source.size() || Source.compare(StringEnd + 1, FormatCall.size(), FormatCall) != 0)
        return std::nullopt;

    const std::size_t First = StringEnd + 1 + FormatCall.size();
    const std::size_t Close = FindClosingBracket(Source, First - 1);
    if (Close == std::string::npos || Close == First)
        return std::nullopt;
    const auto Values = ReadValues(Source.substr(First, Close - First));
    if (!Values)
        return std::nullopt;
    auto Text = WriteInterpolated(Source.substr(Open + 1, StringEnd - Open), *Values);
    if (!Text)
        return std::nullopt;
    if (IsIndexed(Source, Close + 1))
        *Text = "(" + *Text + ")";
    return Interpolation{*Text, Close + 1};
}
}

std::string RestoreInterpolatedStrings(const std::string &Source)
{
    if (Source.find("%*") == std::string::npos)
        return Source;

    std::string Output;
    Output.reserve(Source.size());
    std::size_t Copied = 0;
    std::size_t Position = 0;
    while (Position < Source.size())
    {
        const char Character = Source[Position];
        if (Character == '"' || Character == '\'')
            Position = FindStringEnd(Source, Position) + 1;
        else if (Source.compare(Position, 2, "--") == 0)
            Position = FindCommentEnd(Source, Position);
        else if (auto Found = Character == '(' ? FindInterpolation(Source, Position) : std::nullopt)
        {
            Output.append(Source, Copied, Position - Copied);
            Output += Found->Text;
            Position = Copied = Found->End;
        }
        else
            ++Position;
    }
    return Output.append(Source, Copied);
}
}
