#include "NameScopes.hpp"

#include "Placeholders.hpp"

#include <string_view>

namespace Astra
{
namespace
{
class ScopeFinder
{
public:
    ScopeFinder(const ProgramState &Program, const std::string &Source) : Program(Program), Source(Source)
    {
        Found.Scopes.resize(Program.Symbols.size());
        LastUses.resize(Program.Symbols.size());
        IsClosed.resize(Program.Symbols.size());
    }

    ScopedSymbols Run()
    {
        std::string_view Remaining = Source;
        while (!Remaining.empty())
        {
            const std::size_t End = std::min(Remaining.find('\n'), Remaining.size());
            VisitLine(Remaining.substr(0, End));
            Remaining.remove_prefix(std::min(End + 1, Remaining.size()));
        }
        for (unsigned SymbolId : Found.InOrder)
            if (IsClosed[SymbolId] && LastUses[SymbolId] > Found.Scopes[SymbolId].End)
                Found.Scopes[SymbolId] = {};
        return std::move(Found);
    }

private:
    struct OpenScope
    {
        unsigned SymbolId;
        std::size_t Indent;
    };

    const ProgramState &Program;
    const std::string &Source;
    ScopedSymbols Found;
    std::vector<OpenScope> Open;
    std::vector<std::size_t> LastUses;
    std::vector<bool> IsClosed;
    std::size_t Position = 0;

    void VisitLine(std::string_view Line)
    {
        const std::size_t Indent = Line.find_first_not_of(" \t");
        if (Indent == std::string_view::npos)
            return;
        const std::string_view Text = Line.substr(Indent);
        const bool EndsRepeat = Text.starts_with("until ");
        if (!EndsRepeat)
            CloseScopes(Indent);
        VisitSymbols(Text, Indent);
        if (EndsRepeat)
            CloseScopes(Indent);
    }

    void CloseScopes(std::size_t Indent)
    {
        while (!Open.empty() && Open.back().Indent > Indent)
        {
            Found.Scopes[Open.back().SymbolId].End = Position;
            IsClosed[Open.back().SymbolId] = true;
            Open.pop_back();
        }
    }

    void VisitSymbols(std::string_view Text, std::size_t Indent)
    {
        std::size_t Start = Text.find(SymbolStart);
        while (Start != std::string_view::npos)
        {
            const std::size_t End = Text.find(SymbolEnd, Start);
            if (End == std::string_view::npos)
                throw Error("Internal: unterminated source symbol");
            const unsigned SymbolId = ParsePlaceholderNumber(Text.substr(Start + 1, End - Start - 1));
            if (LastUses.at(SymbolId) == 0)
                Declare(SymbolId, Text, Indent);
            LastUses[SymbolId] = ++Position;
            Start = Text.find(SymbolStart, End + 1);
        }
    }

    void Declare(unsigned SymbolId, std::string_view Text, std::size_t Indent)
    {
        Found.InOrder.push_back(SymbolId);
        const auto &Variable = Program.Symbols[SymbolId];
        const bool IsLocal = Text.starts_with("local ");
        if (Variable.IsClass || Variable.Table != None || (!IsLocal && !Variable.IsParameter))
            return;
        Found.Scopes[SymbolId].First = Position + 1;
        Open.push_back({SymbolId, Variable.IsParameter ? Indent + 1 : Indent});
    }
};
}

ScopedSymbols FindNameScopes(const ProgramState &Program, const std::string &Source)
{
    return ScopeFinder(Program, Source).Run();
}
}
