#include "OutputWriter.hpp"

#include "InterpolatedStrings.hpp"
#include "NameAssigner.hpp"
#include "Placeholders.hpp"
#include "TableLayout.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
// Writing the result

std::map<unsigned, std::string> WriteLocators(ProgramState &Program)
{
    std::map<unsigned, std::string> ExportPaths;
    if (Program.ShouldFindExports())
        ExportPaths = Program.Exports.FindExports(Program.MainExportFrame);

    std::map<unsigned, std::string> Result;
    for (const auto &[PrototypeId, GcLocator] : Program.Locators)
    {
        std::string Locator;
        if (auto Export = ExportPaths.find(PrototypeId); Export != ExportPaths.end())
            Locator = "require(" + Program.Settings.ModulePath + ")" + Export->second;
        else if (Program.Settings.IncludeGcLocators)
            Locator = GcLocator;
        Result[PrototypeId] = Locator.empty() ? "" : " | " + Locator;
    }
    return Result;
}

std::string ReplacePlaceholders(const std::string &Source, const std::vector<Symbol> &Symbols,
                                const std::map<unsigned, std::string> &Locators, std::size_t MaxOutputBytes)
{
    std::string Output;
    Output.reserve(std::min(Source.size(), MaxOutputBytes));
    auto Append = [&](std::string_view Text)
    {
        if (Text.size() > MaxOutputBytes - Output.size())
            throw Error("Generated source exceeds output limit");
        Output.append(Text);
    };

    std::string_view Remaining = Source;
    while (!Remaining.empty())
    {
        std::size_t Start = Remaining.find_first_of(std::string{SymbolStart, LocatorStart});
        Append(Remaining.substr(0, Start));
        if (Start == std::string_view::npos)
            break;

        bool IsSymbol = Remaining[Start] == SymbolStart;
        std::size_t End = Remaining.find(IsSymbol ? SymbolEnd : LocatorEnd, Start);
        if (End == std::string_view::npos)
            throw Error("Internal: unterminated output placeholder");
        unsigned Number = ParsePlaceholderNumber(Remaining.substr(Start + 1, End - Start - 1));
        Append(IsSymbol ? Symbols.at(Number).Name : Locators.at(Number));
        Remaining.remove_prefix(End + 1);
    }
    return Output;
}
}

std::string WriteOutput(ProgramState &Program, const std::string &Source)
{
    auto Locators = WriteLocators(Program);
    Program.Evidence.ApplyTo(Program);
    AssignNames(Program, Source);
    std::string Output = ReplacePlaceholders(Source, Program.Symbols, Locators, Program.Settings.MaxOutputBytes);
    return RestoreInterpolatedStrings(FormatTables(std::move(Output), Program.Settings));
}
}
