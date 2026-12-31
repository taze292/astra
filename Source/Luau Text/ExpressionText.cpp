#include "ExpressionText.hpp"

#include "Identifiers.hpp"
#include "Placeholders.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <string_view>

namespace Astra
{
namespace
{
// Small helpers

bool IsQuote(char Character)
{
    return Character == '"' || Character == '\'';
}

bool IsOpeningBracket(char Character)
{
    return Character == '(' || Character == '[' || Character == '{';
}

bool IsClosingBracket(char Character)
{
    return Character == ')' || Character == ']' || Character == '}';
}

bool CanBeCalled(char Previous)
{
    return IsNameCharacter(Previous) || Previous == SymbolEnd || Previous == ')' || Previous == ']';
}

bool IsParenthesized(const std::string &Text)
{
    return Text.starts_with('(') && FindClosingBracket(Text, 0) == Text.size() - 1;
}

bool SkipName(const std::string &Text, std::size_t &Position)
{
    if (Position < Text.size() && Text[Position] == SymbolStart)
    {
        std::size_t End = Text.find(SymbolEnd, Position);
        if (End == std::string::npos)
            return false;
        Position = End + 1;
        return true;
    }

    std::size_t Start = Position;
    while (Position < Text.size() && IsNameCharacter(Text[Position]))
        ++Position;
    return IsIdentifier(Text.substr(Start, Position - Start));
}

bool IsWholeNegation(const std::string &Text)
{
    std::size_t Start = 0;
    while (Text.compare(Start, 4, "not ") == 0)
        Start += 4;
    if (!Start)
        return false;
    std::string Operand = Text.substr(Start);
    return IsPrefixExpression(Operand) || IsParenthesized(Operand);
}

bool InvertEquality(std::string &Text)
{
    if (Text.find(" and ") != std::string::npos || Text.find(" or ") != std::string::npos)
        return false;
    if (Text.starts_with("if "))
        return false;

    unsigned Depth = 0;
    for (std::size_t Index = 0; Index + 3 < Text.size(); ++Index)
    {
        char Character = Text[Index];
        if (IsQuote(Character))
            Index = FindStringEnd(Text, Index);
        else if (Character == '(' || Character == '[')
            ++Depth;
        else if (Character == ')' || Character == ']')
            --Depth;
        else if (!Depth && Text.compare(Index, 4, " == ") == 0)
        {
            Text.replace(Index, 4, " ~= ");
            return true;
        }
        else if (!Depth && Text.compare(Index, 4, " ~= ") == 0)
        {
            Text.replace(Index, 4, " == ");
            return true;
        }
    }
    return false;
}
}

// Searching and replacing

void ReplaceAll(std::string &Text, const std::string &From, const std::string &To)
{
    std::size_t Position = Text.find(From);
    if (Position == std::string::npos)
        return;
    std::string Result;
    std::size_t Start = 0;
    while (Position != std::string::npos)
    {
        Result.append(Text, Start, Position - Start);
        Result += To;
        Start = Position + From.size();
        Position = Text.find(From, Start);
    }
    Result.append(Text, Start);
    Text = std::move(Result);
}

std::string Join(const std::vector<std::string> &Items, const std::string &Separator)
{
    std::string Result;
    for (const auto &Item : Items)
    {
        if (!Result.empty())
            Result += Separator;
        Result += Item;
    }
    return Result;
}

unsigned CountOccurrences(const std::string &Text, const std::string &Needle, unsigned Limit)
{
    unsigned Count = 0;
    std::size_t Position = Text.find(Needle);
    while (Position != std::string::npos && Count < Limit)
    {
        ++Count;
        Position = Text.find(Needle, Position + Needle.size());
    }
    return Count;
}

std::size_t FindStringEnd(const std::string &Text, std::size_t Start)
{
    char Quote = Text[Start];
    for (std::size_t Index = Start + 1; Index < Text.size(); ++Index)
    {
        if (Text[Index] == '\\')
            ++Index;
        else if (Text[Index] == Quote)
            return Index;
    }
    return Text.size();
}

std::size_t FindLongBracketEnd(const std::string &Text, std::size_t Start)
{
    if (Start >= Text.size() || Text[Start] != '[')
        return Start;
    std::size_t Next = Start + 1;
    while (Next < Text.size() && Text[Next] == '=')
        ++Next;
    if (Next == Text.size() || Text[Next] != '[')
        return Start;
    const std::string Close = "]" + std::string(Next - Start - 1, '=') + "]";
    const std::size_t End = Text.find(Close, Next + 1);
    return End == std::string::npos ? Text.size() : End + Close.size();
}

std::size_t FindCommentEnd(const std::string &Text, std::size_t Start)
{
    const std::size_t Content = Start + 2;
    const std::size_t End = FindLongBracketEnd(Text, Content);
    return End == Content ? std::min(Text.find('\n', Content), Text.size()) : End;
}

std::size_t FindClosingBracket(const std::string &Text, std::size_t Start)
{
    char Open = Text[Start];
    char Close = Open == '(' ? ')' : ']';
    unsigned Depth = 0;
    for (std::size_t Index = Start; Index < Text.size(); ++Index)
    {
        if (IsQuote(Text[Index]))
            Index = FindStringEnd(Text, Index);
        else if (Text[Index] == Open)
            ++Depth;
        else if (Text[Index] == Close && --Depth == 0)
            return Index;
    }
    return std::string::npos;
}

static std::size_t FindBracketOrQuote(const std::string &Text, std::size_t Index)
{
    static constexpr std::string_view Wanted = "\"'()[]{}";
    static constexpr auto IsWanted = []
    {
        std::array<bool, 256> Found{};
        for (const char Letter : Wanted)
            Found[static_cast<unsigned char>(Letter)] = true;
        return Found;
    }();
    constexpr std::size_t NearbyLetters = 16;
    for (const std::size_t End = std::min(Text.size(), Index + NearbyLetters); Index < End; ++Index)
        if (IsWanted[static_cast<unsigned char>(Text[Index])])
            return Index;
    return Text.find_first_of(Wanted, Index);
}

unsigned NestingDepth(const std::string &Text)
{
    unsigned Depth = 0;
    unsigned Deepest = 0;
    for (std::size_t Index = FindBracketOrQuote(Text, 0); Index < Text.size();
         Index = FindBracketOrQuote(Text, Index + 1))
    {
        if (IsQuote(Text[Index]))
            Index = FindStringEnd(Text, Index);
        else if (IsOpeningBracket(Text[Index]))
            Deepest = std::max(Deepest, ++Depth);
        else if (IsClosingBracket(Text[Index]) && Depth)
            --Depth;
    }
    return Deepest;
}

// What kind of expression it is

bool IsLiteral(const std::string &Text)
{
    if (Text.empty())
        return false;
    if (Text == "nil" || Text == "true" || Text == "false" || Text == "{}")
        return true;
    if (IsQuote(Text.front()))
        return FindStringEnd(Text, 0) == Text.size() - 1;

    bool StartsLikeNumber = IsDigit(Text.front()) || (Text.front() == '-' && Text.size() > 1 && IsDigit(Text[1]));
    double Number = 0;
    const char *TextEnd = Text.data() + Text.size();
    auto [ParsedEnd, Problem] = std::from_chars(Text.data(), TextEnd, Number);
    return StartsLikeNumber && Problem == std::errc{} && ParsedEnd == TextEnd;
}

bool IsFunctionValue(const std::string &Text)
{
    return Text.starts_with("function(");
}

bool CanBeExtended(const std::string &Text)
{
    std::size_t NameEnd = 0;
    if (Text.starts_with(SymbolStart))
        NameEnd = Text.find(SymbolEnd) + 1;
    else
        while (NameEnd < Text.size() && IsNameCharacter(Text[NameEnd]))
            ++NameEnd;
    if (!Text.starts_with(SymbolStart) && !IsIdentifier(std::string_view(Text).substr(0, NameEnd)))
        return false;
    if (NameEnd == Text.size())
        return true;
    if (Text[NameEnd] == '.')
        return IsIdentifier(std::string_view(Text).substr(NameEnd + 1));
    return Text[NameEnd] == '[' && FindClosingBracket(Text, NameEnd) == Text.size() - 1;
}

std::string NameClass(const std::string &Text, const std::string &Name)
{
    const std::string_view Start = Text.starts_with("open ") ? "open class" : "class";
    return std::string(Start) + " " + Name + Text.substr(Start.size());
}

bool IsPrefixExpression(const std::string &Text)
{
    std::size_t Position = 0;
    if (!SkipName(Text, Position))
        return false;

    while (Position < Text.size())
    {
        char Character = Text[Position];
        if (Character == '.' || Character == ':')
        {
            ++Position;
            if (!SkipName(Text, Position))
                return false;
        }
        else if (Character == '(' || Character == '[')
        {
            std::size_t End = FindClosingBracket(Text, Position);
            if (End == std::string::npos)
                return false;
            Position = End + 1;
        }
        else
            return false;
    }
    return true;
}

bool IsMultiValueExpression(const std::string &Text)
{
    return Text == "..." || (Text.ends_with(')') && IsPrefixExpression(Text));
}

bool IsMultiValuePosition(const std::string &Text, std::size_t Begin, std::size_t End, bool AtEndOfText)
{
    std::size_t Next = End;
    while (Next < Text.size() && Text[Next] == ' ')
        ++Next;
    if (Next == Text.size())
        return AtEndOfText;
    if (Text[Next] == '}')
        return true;
    if (Text[Next] != ')')
        return false;

    unsigned Depth = 0;
    for (std::size_t Index = Begin; Index-- > 0;)
    {
        char Character = Text[Index];
        if (IsQuote(Character))
        {
            while (Index-- > 0 && !(Text[Index] == Character && (Index == 0 || Text[Index - 1] != '\\')))
                ;
            if (Index == std::size_t(-1))
                return true;
            continue;
        }
        if (IsClosingBracket(Character))
            ++Depth;
        else if (IsOpeningBracket(Character))
        {
            if (Depth)
            {
                --Depth;
                continue;
            }
            if (Character != '(')
                return true;

            std::size_t Before = Index;
            while (Before && Text[Before - 1] == ' ')
                --Before;
            if (!Before)
                return false;
            char Previous = Text[Before - 1];
            return CanBeCalled(Previous) || IsQuote(Previous);
        }
    }
    return true;
}

bool IsIndexedOrCalled(const std::string &Text, std::size_t End)
{
    return End < Text.size() && std::string_view(".:[(").find(Text[End]) != std::string_view::npos;
}

// Adding and removing parentheses

std::string ParenthesizeFor(const std::string &Value, const std::string &Text, std::size_t End)
{
    bool IsPowerBase = Value.starts_with('-') && Text.compare(std::min(End, Text.size()), 3, " ^ ") == 0;
    bool NeedsPrefix = IsIndexedOrCalled(Text, End) && !IsPrefixExpression(Value) && !IsParenthesized(Value);
    return IsPowerBase || NeedsPrefix ? "(" + Value + ")" : Value;
}

std::string LimitToOneValue(const std::string &Text)
{
    std::string Value = RemoveOuterParentheses(Text);
    return IsMultiValueExpression(Value) ? "(" + Value + ")" : Text;
}

std::string RemoveOuterParentheses(std::string Text)
{
    while (Text.size() >= 2 && IsParenthesized(Text))
        Text = Text.substr(1, Text.size() - 2);
    return Text;
}

std::string RemovePrefixParentheses(std::string Text)
{
    if (Text.find('\n') != std::string::npos)
        return Text;

    for (std::size_t Position = 0; Position < Text.size(); ++Position)
    {
        if (IsQuote(Text[Position]))
        {
            Position = FindStringEnd(Text, Position);
            continue;
        }
        if (Text[Position] != '(')
            continue;

        std::size_t Before = Position;
        while (Before && std::isspace(static_cast<unsigned char>(Text[Before - 1])))
            --Before;
        if (Before && CanBeCalled(Text[Before - 1]))
            continue;

        std::size_t End = FindClosingBracket(Text, Position);
        if (End == std::string::npos || End + 1 == Text.size())
            continue;
        char Next = Text[End + 1];
        bool IsIndexedOrCalled = Next == '.' || Next == ':' || Next == '[' || Next == '(';
        if (!IsIndexedOrCalled || !IsPrefixExpression(Text.substr(Position + 1, End - Position - 1)))
            continue;

        Text.erase(End, 1);
        Text.erase(Position, 1);
        if (Position)
            --Position;
    }
    return Text;
}

// Conditions

std::string NegateCondition(std::string Text)
{
    Text = RemoveOuterParentheses(std::move(Text));
    if (Text.starts_with("not "))
    {
        std::string Operand = Text.substr(4);
        if (IsPrefixExpression(Operand) || IsParenthesized(Operand))
            return RemoveOuterParentheses(Operand);
    }
    return "not " + (IsPrefixExpression(Text) ? Text : "(" + Text + ")");
}

std::string CleanCondition(std::string Text)
{
    Text = RemoveOuterParentheses(RemovePrefixParentheses(std::move(Text)));
    if (!Text.starts_with("not ") || !IsWholeNegation(Text))
        return Text;

    std::string Operand = RemoveOuterParentheses(Text.substr(4));
    if (IsWholeNegation(Operand))
        return CleanCondition(Operand.substr(4));
    if (InvertEquality(Operand))
        return Operand;
    return NegateCondition(Operand);
}

std::vector<std::string> SplitAtOperator(const std::string &Text, const std::string &Operator)
{
    std::vector<std::string> Parts;
    unsigned Depth = 0;
    std::size_t PartStart = 0;
    for (std::size_t Index = 0; Index < Text.size(); ++Index)
    {
        if (IsQuote(Text[Index]))
            Index = FindStringEnd(Text, Index);
        else if (IsOpeningBracket(Text[Index]))
            ++Depth;
        else if (IsClosingBracket(Text[Index]))
            --Depth;
        else if (!Depth && Text.compare(Index, Operator.size(), Operator) == 0)
        {
            Parts.push_back(Text.substr(PartStart, Index - PartStart));
            Index += Operator.size() - 1;
            PartStart = Index + 1;
        }
    }
    Parts.push_back(Text.substr(PartStart));
    return Parts;
}

std::string FormatCondition(std::string Text, unsigned ParentPrecedence)
{
    Text = CleanCondition(std::move(Text));
    if (Text.starts_with("if ") || Text.find('\n') != std::string::npos)
        return ParentPrecedence == 0 || IsPrefixExpression(Text) ? Text : "(" + Text + ")";

    const std::pair<unsigned, std::string> Operators[] = {{1, " or "}, {2, " and "}};
    for (const auto &[Precedence, Operator] : Operators)
    {
        auto Parts = SplitAtOperator(Text, Operator);
        if (Parts.size() == 1)
            continue;
        for (auto &Part : Parts)
            Part = FormatCondition(Part, Precedence);
        Text = Join(Parts, Operator);
        return Precedence < ParentPrecedence ? "(" + Text + ")" : Text;
    }
    return Text;
}
}
