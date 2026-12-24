#include "EvaluationOrder.hpp"

#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace Astra
{
namespace
{
bool IsLetter(char Character)
{
    return IsNameCharacter(Character) && !IsDigit(Character);
}

class PrefixScanner
{
public:
    PrefixScanner(const std::string &Text, const std::set<std::string> &ImportPaths)
        : Text(Text), ImportPaths(ImportPaths)
    {
    }

    bool RunsNothing()
    {
        while (Position < Text.size())
            if (!SkipNext())
                return false;
        return true;
    }

private:
    const std::string &Text;
    const std::set<std::string> &ImportPaths;
    std::size_t Position = 0;

    bool Follows(std::size_t Start, std::string_view Expected) const
    {
        return Start <= Text.size() && Text.compare(Start, Expected.size(), Expected) == 0;
    }

    void SkipNameCharacters()
    {
        while (Position < Text.size() && IsNameCharacter(Text[Position]))
            ++Position;
    }

    bool SkipNext()
    {
        const char Next = Text[Position];
        if (Next == SymbolStart)
        {
            Position = Text.find(SymbolEnd, Position) + 1;
            return true;
        }
        if (Next == '"' || Next == '\'')
        {
            Position = FindStringEnd(Text, Position) + 1;
            return Position <= Text.size();
        }
        if (IsDigit(Next))
            return SkipNumber();
        if (Follows(Position, ".."))
        {
            Position += 2;
            return true;
        }
        if (Next == '.' || Next == ':')
            return SkipMember();
        if (Next == '[')
            return SkipIndex();
        if (Next == '(')
            return SkipParenthesis();
        if (IsLetter(Next))
            return SkipWord();
        ++Position;
        return std::isspace(static_cast<unsigned char>(Next)) ||
               std::string_view(",+-*/%^#<>=~{}]").find(Next) != std::string_view::npos;
    }

    bool SkipNumber()
    {
        while (Position < Text.size() && (IsLetterOrDigit(Text[Position]) || Text[Position] == '.'))
            ++Position;
        return true;
    }

    bool SkipMember()
    {
        const bool IsMethod = Text[Position] == ':';
        const std::size_t Start = ++Position;
        SkipNameCharacters();
        if (Position == Start)
            return false;
        if (IsMethod)
            return Follows(Position, "(") && FindClosingBracket(Text, Position) == std::string::npos;
        return Follows(Position, " = ");
    }

    bool SkipIndex()
    {
        std::size_t Close = FindClosingBracket(Text, Position);
        ++Position;
        return Close == std::string::npos || Follows(Close + 1, " = ");
    }

    bool SkipParenthesis()
    {
        std::size_t End = Position;
        while (End > 0 && Text[End - 1] == ' ')
            --End;
        std::size_t WordStart = End;
        while (WordStart > 0 && IsNameCharacter(Text[WordStart - 1]))
            --WordStart;
        const char Before = End > 0 ? Text[End - 1] : ' ';
        bool IsCall = Before == SymbolEnd || Before == ')' || Before == ']' ||
                      IsIdentifier(std::string_view(Text).substr(WordStart, End - WordStart));
        const std::size_t Close = FindClosingBracket(Text, Position);
        if (Close == std::string::npos)
        {
            ++Position;
            return true;
        }
        bool HasRun = (IsCall && !FollowsConstructor(WordStart)) ||
                      !HasOnlyPlainValues(Text.substr(Position + 1, Close - Position - 1));
        Position = Close + 1;
        return !HasRun;
    }

    static bool HasOnlyPlainValues(const std::string &List)
    {
        const auto Values = SplitAtOperator(List, ", ");
        return List.empty() || std::all_of(Values.begin(), Values.end(), [](const std::string &Value)
                                           { return IsLiteral(Value) || AsSymbol(Value); });
    }

    bool FollowsConstructor(std::size_t NameStart) const
    {
        for (std::string_view Type : {"Vector3.", "Vector2.", "CFrame.", "Color3.", "UDim2.", "UDim."})
            if (NameStart >= Type.size() && Follows(NameStart - Type.size(), Type) &&
                ImportPaths.contains(Text.substr(NameStart - Type.size(), Position - NameStart + Type.size())))
                return NameStart == Type.size() || !IsNameCharacter(Text[NameStart - Type.size() - 1]);
        return false;
    }

    bool SkipWord()
    {
        for (std::string_view Constant : {"math.huge", "math.pi"})
            if (Follows(Position, Constant))
            {
                Position += Constant.size();
                return true;
            }
        if (std::size_t Length = ImportLength(); Length > 0)
        {
            Position += Length;
            return true;
        }
        const std::size_t Start = Position;
        SkipNameCharacters();
        const auto Word = std::string_view(Text).substr(Start, Position - Start);
        return Word == "return" || Word == "in" || Word == "if" || Word == "not" || Word == "nil" || Word == "true" ||
               Word == "false";
    }

    std::size_t ImportLength() const
    {
        std::size_t Longest = 0;
        for (const auto &Path : ImportPaths)
        {
            std::size_t End = Position + Path.size();
            bool IsWholeName = End >= Text.size() || !IsNameCharacter(Text[End]);
            if (Follows(Position, Path) && IsWholeName)
                Longest = std::max(Longest, Path.size());
        }
        return Longest;
    }
};
}

bool RunsCodeBefore(const std::string &TextBefore, const std::set<std::string> &ImportPaths)
{
    return !PrefixScanner(TextBefore, ImportPaths).RunsNothing();
}
}
