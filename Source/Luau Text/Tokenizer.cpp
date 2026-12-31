#include "ExpressionParser.hpp"

#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"

#include <algorithm>
#include <cctype>

namespace Astra
{
namespace
{
class Tokenizer
{
public:
    Tokenizer(const std::string &Source, std::vector<Token> &Tokens) : Source(Source), Tokens(Tokens)
    {
        constexpr std::size_t UsualTokenSize = 4;
        Tokens.reserve(Source.size() / UsualTokenSize + 2);
    }

    bool Run()
    {
        for (;;)
        {
            SkipSpacesAndComments();
            if (Position >= Source.size())
            {
                Tokens.push_back({TokenKind::EndOfText, std::uint32_t(Position), std::uint32_t(Position), {}});
                return true;
            }
            if (!ReadToken())
                return false;
        }
    }

private:
    const std::string &Source;
    std::vector<Token> &Tokens;
    std::size_t Position = 0;

    bool StartsWith(std::string_view Text) const
    {
        return Source.compare(Position, Text.size(), Text) == 0;
    }

    std::string_view TextFrom(std::size_t Begin) const
    {
        return std::string_view(Source).substr(Begin, Position - Begin);
    }

    void AddToken(TokenKind Kind, std::size_t Begin)
    {
        Tokens.push_back({Kind, std::uint32_t(Begin), std::uint32_t(Position), TextFrom(Begin)});
    }

    // Spaces and comments

    bool IsLongBracket() const
    {
        return FindLongBracketEnd(Source, Position) != Position;
    }

    void SkipSpacesAndComments()
    {
        while (Position < Source.size())
        {
            if (std::isspace(static_cast<unsigned char>(Source[Position])))
                ++Position;
            else if (StartsWith("--"))
                Position = FindCommentEnd(Source, Position);
            else
                return;
        }
    }

    // Reading one token

    bool ReadToken()
    {
        std::size_t Begin = Position;
        char Character = Source[Position];
        bool NextIsDigit = Position + 1 < Source.size() && IsDigit(Source[Position + 1]);

        if (Character == SymbolStart)
        {
            if (!SkipPlaceholder())
                return false;
            AddToken(TokenKind::Name, Begin);
            return true;
        }
        if (IsDigit(Character) || (Character == '.' && NextIsDigit))
        {
            SkipNumber();
            AddToken(TokenKind::Number, Begin);
            return true;
        }
        if (IsNameCharacter(Character))
            return ReadWord();
        if (Character == '"' || Character == '\'')
        {
            if (!SkipString())
                return false;
            AddToken(TokenKind::String, Begin);
            return true;
        }
        if (IsLongBracket())
            return false;
        return ReadSymbol();
    }

    bool ReadWord()
    {
        std::size_t Begin = Position;
        std::string_view Word = SkipWord();
        if (Word == "function")
        {
            if (!SkipFunctionBody())
                return false;
            AddToken(TokenKind::Function, Begin);
            return true;
        }
        bool IsReserved = IsKeyword(Word) || Word == "continue";
        AddToken(IsReserved ? TokenKind::Keyword : TokenKind::Name, Begin);
        return true;
    }

    bool ReadSymbol()
    {
        static constexpr std::string_view LongSymbols[] = {
            "..=", "//=", "...", "..", "==", "~=", "<=", ">=", "//", "+=", "-=", "*=", "/=", "%=", "^="};
        static constexpr std::string_view ShortSymbols = "+-*/%^#<>=(){}[];:,.";
        if (StartsWith("::"))
            return false;

        std::size_t Begin = Position;
        std::size_t Length = ShortSymbols.find(Source[Position]) != std::string_view::npos ? 1 : 0;
        const char Second = Position + 1 < Source.size() ? Source[Position + 1] : ' ';
        if (Second == '=' || Second == '.' || Second == '/')
            for (std::string_view Symbol : LongSymbols)
                if (Length < 2 && StartsWith(Symbol))
                    Length = Symbol.size();
        if (!Length)
            return false;

        Position += Length;
        AddToken(TokenKind::Symbol, Begin);
        return true;
    }

    bool SkipPlaceholder()
    {
        std::size_t End = Source.find(SymbolEnd, Position);
        if (End == std::string::npos)
            return false;
        Position = End + 1;
        return true;
    }

    std::string_view SkipWord()
    {
        std::size_t Begin = Position;
        while (Position < Source.size() && IsNameCharacter(Source[Position]))
            ++Position;
        return TextFrom(Begin);
    }

    void SkipNumber()
    {
        if (StartsWith("0x") || StartsWith("0X") || StartsWith("0b") || StartsWith("0B"))
            Position += 2;
        while (Position < Source.size())
        {
            char Character = Source[Position];
            char Next = Position + 1 < Source.size() ? Source[Position + 1] : ' ';
            bool HasSignedExponent = (Character == 'e' || Character == 'E') && (Next == '+' || Next == '-');
            if (HasSignedExponent)
                Position += 2;
            else if (IsNameCharacter(Character) || Character == '.')
                ++Position;
            else
                return;
        }
    }

    bool SkipString()
    {
        std::size_t End = FindStringEnd(Source, Position);
        if (End >= Source.size())
            return false;
        for (std::size_t Index = Position; Index < End; ++Index)
        {
            if (Source[Index] == '\n')
                return false;
            if (Source[Index] == '\\')
                ++Index;
        }
        Position = End + 1;
        return true;
    }

    enum class Opened
    {
        Block,
        IfExpression
    };

    // Functions inside of expressions

    bool SkipFunctionBody()
    {
        std::vector<Opened> Open{Opened::Block};
        bool ExpectsValue = false;
        for (;;)
        {
            SkipSpacesAndComments();
            if (Position >= Source.size())
                return false;

            char Character = Source[Position];
            if (Character == '"' || Character == '\'')
            {
                if (!SkipString())
                    return false;
                ExpectsValue = false;
            }
            else if (Character == SymbolStart)
            {
                if (!SkipPlaceholder())
                    return false;
                ExpectsValue = false;
            }
            else if (IsDigit(Character))
            {
                SkipNumber();
                ExpectsValue = false;
            }
            else if (IsNameCharacter(Character))
            {
                std::string_view Word = SkipWord();
                if (!SkipBodyWord(Word, Open, ExpectsValue))
                    return false;
                if (Open.empty())
                    return Word == "end";
            }
            else if (IsLongBracket())
                return false;
            else
            {
                ExpectsValue = std::string_view(")]};").find(Character) == std::string_view::npos;
                ++Position;
            }
        }
    }

    static bool SkipBodyWord(std::string_view Word, std::vector<Opened> &Open, bool &ExpectsValue)
    {
        bool IsInIfExpression = Open.back() == Opened::IfExpression;
        if (Word == "if")
        {
            Open.push_back(ExpectsValue ? Opened::IfExpression : Opened::Block);
            ExpectsValue = true;
        }
        else if (Word == "then" || Word == "else")
        {
            ExpectsValue = IsInIfExpression;
            if (Word == "else" && IsInIfExpression)
                Open.pop_back();
        }
        else if (Word == "function" || Word == "do" || Word == "repeat")
        {
            Open.push_back(Opened::Block);
            ExpectsValue = false;
        }
        else if (Word == "end" || Word == "until")
        {
            if (IsInIfExpression)
                return false;
            Open.pop_back();
            ExpectsValue = Word == "until";
        }
        else
        {
            static constexpr std::string_view BeforeValue[] = {"return", "and", "or", "not", "while", "elseif", "in"};
            ExpectsValue = std::ranges::find(BeforeValue, Word) != std::end(BeforeValue);
        }
        return true;
    }
};
}

bool Tokenize(const std::string &Source, std::vector<Token> &Tokens)
{
    return Tokenizer(Source, Tokens).Run();
}
}
