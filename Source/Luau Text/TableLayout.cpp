#include "TableLayout.hpp"

#include "ExpressionText.hpp"
#include "Identifiers.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <optional>
#include <string_view>
#include <vector>

namespace Astra
{
namespace
{
// Splitting the source into pieces

struct Piece
{
    std::size_t Begin;
    std::size_t End;
    std::string_view Text;
};

class TableScanner
{
public:
    explicit TableScanner(const std::string &Source) : Source(Source) {}

    std::vector<Piece> Scan()
    {
        std::vector<Piece> Pieces;
        unsigned BraceDepth = 0;
        while (Position < Source.size())
        {
            if (std::isspace(static_cast<unsigned char>(Source[Position])))
            {
                ++Position;
                continue;
            }
            if (Source.compare(Position, 2, "--") == 0)
            {
                Position = FindCommentEnd(Source, Position);
                continue;
            }

            std::size_t Begin = Position;
            SkipPiece();
            auto Text = std::string_view(Source).substr(Begin, Position - Begin);
            if (Text == "{")
                ++BraceDepth;
            if (BraceDepth)
                Pieces.push_back({Begin, Position, Text});
            if (Text == "}" && BraceDepth)
                --BraceDepth;
        }
        return Pieces;
    }

private:
    const std::string &Source;
    std::size_t Position = 0;

    void SkipPiece()
    {
        char First = Source[Position];
        if (First == '\'' || First == '"')
            Position = std::min(FindStringEnd(Source, Position) + 1, Source.size());
        else if (std::size_t End = FindLongBracketEnd(Source, Position); End != Position)
            Position = End;
        else if (IsNameCharacter(First))
            while (Position < Source.size() && IsNameCharacter(Source[Position]))
                ++Position;
        else
            ++Position;
    }
};

// Finding tables

struct Field
{
    std::size_t Begin;
    std::size_t End;
};

struct Table
{
    std::size_t Open;
    std::size_t Close;
    std::vector<Field> Fields;
    bool ContainsFunction = false;
};

std::vector<Table> FindTables(const std::vector<Piece> &Pieces)
{
    std::vector<Table> Tables;
    std::vector<std::size_t> OpenBrackets;
    std::vector<std::size_t> OpenTables;
    auto IsInsideTable = [&]
    {
        return !OpenBrackets.empty() && Pieces[OpenBrackets.back()].Text == "{";
    };

    for (std::size_t Index = 0; Index < Pieces.size(); ++Index)
    {
        auto Text = Pieces[Index].Text;
        if (Text == "function")
        {
            for (std::size_t Open : OpenTables)
                Tables[Open].ContainsFunction = true;
        }
        else if (Text == "{" || Text == "(" || Text == "[")
        {
            OpenBrackets.push_back(Index);
            if (Text == "{")
            {
                OpenTables.push_back(Tables.size());
                Tables.push_back({Index, Index, {{Index + 1, Index + 1}}});
            }
        }
        else if ((Text == "," || Text == ";") && IsInsideTable())
        {
            auto &Fields = Tables[OpenTables.back()].Fields;
            Fields.back().End = Index;
            Fields.push_back({Index + 1, Index + 1});
        }
        else if ((Text == "}" || Text == ")" || Text == "]") && !OpenBrackets.empty())
        {
            if (Text == "}" && IsInsideTable())
            {
                auto &Finished = Tables[OpenTables.back()];
                Finished.Close = Index;
                Finished.Fields.back().End = Index;
                if (Finished.Fields.back().Begin == Index)
                    Finished.Fields.pop_back();
                OpenTables.pop_back();
            }
            OpenBrackets.pop_back();
        }
    }
    return Tables;
}

// Writing tables

class TableFormatter
{
public:
    TableFormatter(const std::string &Source, const std::vector<Piece> &Pieces, const Options &Settings)
        : Source(Source), Pieces(Pieces), Settings(Settings)
    {
    }

    void Format(const Table &Current)
    {
        if (Current.Close <= Current.Open + 1)
            return;
        FormatPadding(Pieces[Current.Open].End, Pieces[Current.Open + 1].Begin);
        FormatPadding(Pieces[Current.Close - 1].End, Pieces[Current.Close].Begin);
        if (Settings.CompactArrays && !Current.ContainsFunction)
            CompactArray(Current);
    }

    std::string Result()
    {
        std::stable_sort(Edits.begin(), Edits.end(),
                         [](const Edit &Left, const Edit &Right)
                         {
                             if (Left.Begin != Right.Begin)
                                 return Left.Begin < Right.Begin;
                             return Left.OnlyAddsText > Right.OnlyAddsText;
                         });

        std::string Output;
        Output.reserve(Source.size());
        std::size_t Position = 0;
        for (const auto &Change : Edits)
        {
            if (Change.Begin < Position)
                continue;
            Output.append(Source, Position, Change.Begin - Position);
            Output += Change.Text;
            Position = Change.End;
        }
        Output.append(Source, Position);
        return Output;
    }

private:
    struct Edit
    {
        std::size_t Begin;
        std::size_t End;
        std::string Text;
        bool OnlyAddsText = false;
    };

    const std::string &Source;
    const std::vector<Piece> &Pieces;
    const Options &Settings;
    std::vector<Edit> Edits;

    void FormatPadding(std::size_t Begin, std::size_t End)
    {
        std::string Current = Source.substr(Begin, End - Begin);
        std::string Wanted = Settings.SpaceInsideTableBraces ? " " : "";
        if (Current != Wanted && Current.find_first_not_of(" \t") == std::string::npos)
            Edits.push_back({Begin, End, Wanted});
    }

    bool HasBracketKey(const Field &Item) const
    {
        return Item.End >= Item.Begin + 5 && Pieces[Item.Begin].Text == "[" && Pieces[Item.Begin + 2].Text == "]" &&
               Pieces[Item.Begin + 3].Text == "=";
    }

    std::optional<unsigned> ArrayIndex(const Field &Item) const
    {
        if (!HasBracketKey(Item))
            return std::nullopt;
        unsigned Index = 0;
        auto Text = Pieces[Item.Begin + 1].Text;
        auto [ParsedEnd, Problem] = std::from_chars(Text.data(), Text.data() + Text.size(), Index);
        if (Problem != std::errc{} || ParsedEnd != Text.data() + Text.size())
            return std::nullopt;
        return Index;
    }

    bool HasTextKey(const Field &Item) const
    {
        if (Item.End >= Item.Begin + 3 && Pieces[Item.Begin + 1].Text == "=" && IsIdentifier(Pieces[Item.Begin].Text))
            return true;
        char KeyStart = HasBracketKey(Item) ? Pieces[Item.Begin + 1].Text.front() : ' ';
        return KeyStart == '\'' || KeyStart == '"';
    }

    std::string ValueText(const Field &Item) const
    {
        std::size_t Begin = Pieces[Item.Begin + 4].Begin;
        return Source.substr(Begin, Pieces[Item.End - 1].End - Begin);
    }

    std::size_t CountArrayFields(const Table &Current) const
    {
        std::size_t Count = 0;
        for (const auto &Item : Current.Fields)
        {
            if (ArrayIndex(Item) != Count + 1)
                break;
            std::size_t KeyBegin = Pieces[Item.Begin].Begin;
            std::string KeyText = Source.substr(KeyBegin, Pieces[Item.Begin + 4].Begin - KeyBegin);
            bool HasComment = KeyText.find("--") != std::string::npos;
            if (HasComment || RemoveOuterParentheses(ValueText(Item)) == "nil")
                break;
            ++Count;
        }
        return Count;
    }

    bool CanRemoveKeys(const Table &Current, std::size_t ArrayFields) const
    {
        for (std::size_t Index = ArrayFields; Index < Current.Fields.size(); ++Index)
        {
            const auto &Item = Current.Fields[Index];
            if (auto Key = ArrayIndex(Item))
            {
                if (*Key >= 1 && *Key <= ArrayFields)
                    return false;
            }
            else if (!HasTextKey(Item))
                return false;
        }
        return true;
    }

    void CompactArray(const Table &Current)
    {
        std::size_t ArrayFields = CountArrayFields(Current);
        if (!ArrayFields || !CanRemoveKeys(Current, ArrayFields))
            return;

        for (std::size_t Index = 0; Index < ArrayFields; ++Index)
        {
            const auto &Item = Current.Fields[Index];
            std::size_t ValueBegin = Pieces[Item.Begin + 4].Begin;
            std::size_t ValueEnd = Pieces[Item.End - 1].End;

            bool IsLast = Index + 1 == Current.Fields.size();
            bool NeedsParentheses = IsLast && (Pieces[Item.End - 1].Text == ")" || ValueText(Item) == "...");
            Edits.push_back({Pieces[Item.Begin].Begin, ValueBegin, NeedsParentheses ? "(" : ""});
            if (NeedsParentheses)
                Edits.push_back({ValueEnd, ValueEnd, ")", true});
        }
    }
};
}

std::string FormatTables(std::string Source, const Options &Settings)
{
    if (Source.find('{') == std::string::npos)
        return Source;

    std::vector<Piece> Pieces = TableScanner(Source).Scan();
    TableFormatter Formatter(Source, Pieces, Settings);
    for (const auto &Current : FindTables(Pieces))
        Formatter.Format(Current);
    return Formatter.Result();
}
}
