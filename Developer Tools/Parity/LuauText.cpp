#include "LuauText.hpp"

#include <algorithm>

namespace Astra::Parity
{
namespace
{
std::size_t FindLongBracketEnd(std::string_view Source, std::size_t Start)
{
    if (Start >= Source.size() || Source[Start] != '[')
        return 0;
    const std::size_t Second = Source.find_first_not_of('=', Start + 1);
    if (Second == std::string_view::npos || Source[Second] != '[')
        return 0;
    const std::string Close = "]" + std::string(Second - Start - 1, '=') + "]";
    const std::size_t End = Source.find(Close, Second + 1);
    return End == std::string_view::npos ? Source.size() : End + Close.size();
}

std::size_t FindQuoteEnd(std::string_view Source, std::size_t Start)
{
    for (std::size_t Position = Start + 1; Position < Source.size(); ++Position)
    {
        if (Source[Position] == '\\')
            ++Position;
        else if (Source[Position] == Source[Start])
            return Position + 1;
    }
    return Source.size();
}

enum class PieceKind
{
    Comment,
    String,
    Space,
    Other
};

struct Piece
{
    PieceKind Kind;
    std::size_t End;
};

Piece ReadPiece(std::string_view Source, std::size_t Start)
{
    if (Source.substr(Start, 2) == "--")
    {
        if (const std::size_t End = FindLongBracketEnd(Source, Start + 2))
            return {PieceKind::Comment, End};
        return {PieceKind::Comment, std::min(Source.find('\n', Start), Source.size())};
    }
    const char Letter = Source[Start];
    if (Letter == '"' || Letter == '\'' || Letter == '`')
        return {PieceKind::String, FindQuoteEnd(Source, Start)};
    if (const std::size_t End = FindLongBracketEnd(Source, Start))
        return {PieceKind::String, End};
    const bool IsSpace = Letter == ' ' || Letter == '\t' || Letter == '\r' || Letter == '\n';
    return {IsSpace ? PieceKind::Space : PieceKind::Other, Start + 1};
}
}

bool HasComment(std::string_view Source)
{
    for (std::size_t Position = 0; Position < Source.size();)
    {
        const Piece Next = ReadPiece(Source, Position);
        if (Next.Kind == PieceKind::Comment)
            return true;
        Position = Next.End;
    }
    return false;
}

std::string RemoveLayout(std::string_view Source)
{
    std::string Out;
    bool NeedsSpace = false;
    for (std::size_t Position = 0; Position < Source.size();)
    {
        const Piece Next = ReadPiece(Source, Position);
        if (Next.Kind == PieceKind::Comment || Next.Kind == PieceKind::Space)
            NeedsSpace = true;
        else
        {
            if (NeedsSpace && !Out.empty())
                Out += ' ';
            NeedsSpace = false;
            Out += Source.substr(Position, Next.End - Position);
        }
        Position = Next.End;
    }
    return Out;
}
}
