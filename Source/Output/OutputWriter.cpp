#include "OutputWriter.hpp"

#include "Identifiers.hpp"
#include "InterpolatedStrings.hpp"
#include "Placeholders.hpp"
#include "TableLayout.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
// Choosing names

class NameAssigner
{
public:
    explicit NameAssigner(ProgramState &Program) : Program(Program), Settings(Program.Settings) {}

    void AssignNames(const std::string &Source)
    {
        Uses.resize(Program.Symbols.size());
        std::size_t Position = 0;
        for (unsigned SymbolId : FindSymbols(Source))
        {
            auto &Use = Uses.at(SymbolId);
            Use.Last = ++Position;
            if (Use.First != 0)
                continue;
            Use.First = Position;
            const auto &Variable = Program.Symbols[SymbolId];
            SymbolsByFunction[Variable.Owner].push_back(SymbolId);
            if (Variable.IsClass)
                ClassNames.insert(BaseName(Variable));
        }
        for (const auto &[Function, SymbolIds] : SymbolsByFunction)
            AssignInFunction(Function);
    }

private:
    ProgramState &Program;
    const Options &Settings;
    std::map<unsigned, std::vector<unsigned>> SymbolsByFunction;
    std::map<unsigned, std::set<std::string>> UsedNames;
    std::set<std::string> ClassNames;

    struct UseRange
    {
        std::size_t First = 0;
        std::size_t Last = 0;
    };

    std::vector<UseRange> Uses;

    struct Counters
    {
        std::map<std::string, unsigned> Numbered;
        std::map<std::string, unsigned> Repeated;
        std::map<std::string, std::size_t> LoopNameEnds;
    };

    void AssignInFunction(unsigned Function)
    {
        if (UsedNames.contains(Function))
            return;
        auto &Used = UsedNames[Function];
        Used = Program.GlobalNames;
        for (unsigned Parent : Program.ParentFunctions[Function])
        {
            AssignInFunction(Parent);
            Used.insert(UsedNames[Parent].begin(), UsedNames[Parent].end());
        }

        auto Found = SymbolsByFunction.find(Function);
        if (Found == SymbolsByFunction.end())
            return;

        for (unsigned SymbolId : Found->second)
            if (Program.Symbols[SymbolId].IsSelf)
                Used.insert("self");

        Counters Last;
        AssignClassNames(Function, Found->second, Used, Last);
        for (unsigned SymbolId : Found->second)
        {
            auto &Variable = Program.Symbols[SymbolId];
            if (Variable.IsClass)
                continue;
            if (Variable.IsSelf)
                Variable.Name = "self";
            else if (Variable.IsUnused && !Program.GlobalNames.contains("_"))
                Variable.Name = "_";
            else
            {
                std::string Name = HasNoRealName(Variable) ? std::string() : NameOfEndedLoop(SymbolId, Last);
                if (Name.empty())
                    Name =
                        HasNoRealName(Variable) ? NumberedName(Variable, Used, Last) : FreeName(Variable, Used, Last);
                Variable.Name = std::move(Name);
                Used.insert(Variable.Name);
                if (Variable.IsLoopVariable)
                    Last.LoopNameEnds[Variable.Name] = Uses[SymbolId].Last;
                if (Variable.Table != None)
                    Variable.Name = Program.Symbols[Variable.Table].Name + "." + Variable.Name;
            }
        }
    }

    void AssignClassNames(unsigned Function, const std::vector<unsigned> &SymbolIds, std::set<std::string> &Used,
                          Counters &Last)
    {
        std::map<std::string, std::size_t> NameEnds;
        std::set<std::string> OuterNames;
        for (unsigned SymbolId : SymbolIds)
        {
            auto &Variable = Program.Symbols[SymbolId];
            if (!Variable.IsClass)
                continue;
            if (OuterNames.empty())
                OuterNames = FindOuterNames(Function);
            const std::string Name = BaseName(Variable);
            auto Previous = NameEnds.find(Name);
            const bool IsFree = Previous == NameEnds.end() || Previous->second < Uses[SymbolId].First;
            Variable.Name = IsFree && !OuterNames.contains(Name) ? Name : FreeName(Variable, Used, Last);
            Used.insert(Variable.Name);
            NameEnds[Variable.Name] = Uses[SymbolId].Last;
        }
        Used.insert(ClassNames.begin(), ClassNames.end());
    }

    std::set<std::string> FindOuterNames(unsigned Function) const
    {
        std::set<std::string> Names;
        std::set<unsigned> Visited;
        AddGlobals(Function, Names, Visited);
        if (auto Captured = Program.CapturedSymbols.find(Function); Captured != Program.CapturedSymbols.end())
            for (unsigned SymbolId : Captured->second)
                Names.insert(Program.Symbols[SymbolId].Name);
        return Names;
    }

    void AddGlobals(unsigned Function, std::set<std::string> &Names, std::set<unsigned> &Visited) const
    {
        if (!Visited.insert(Function).second)
            return;
        const auto &Proto = Program.Bytecode.Prototypes[Function];
        for (const auto &Instr : Proto.Instructions)
        {
            if (Instr.Op == Opcode::GetGlobal || Instr.Op == Opcode::SetGlobal)
                Names.insert(Proto.Constants[Instr.Aux].Text);
            if (Instr.Op == Opcode::GetImport)
                Names.insert(Proto.Constants[(Instr.Aux >> 20) & 1023].Text);
        }
        for (const auto &Value : Proto.Constants)
            if (Value.Kind == ConstantKind::Closure)
                AddGlobals(Value.Index, Names, Visited);
        for (unsigned Child : Proto.Children)
            AddGlobals(Child, Names, Visited);
    }

    std::string NameOfEndedLoop(unsigned SymbolId, const Counters &Last) const
    {
        const auto &Variable = Program.Symbols[SymbolId];
        const std::string Base = BaseName(Variable);
        const unsigned Highest = Last.Repeated.contains(Base) ? Last.Repeated.at(Base) : 2;
        for (unsigned Number = 1; Variable.IsLoopVariable && Number < Highest; ++Number)
        {
            auto Found = Last.LoopNameEnds.find(Number == 1 ? Base : Base + std::to_string(Number));
            if (Found != Last.LoopNameEnds.end() && Found->second < Uses[SymbolId].First)
                return Found->first;
        }
        return {};
    }

    std::string BaseName(const Symbol &Variable) const
    {
        bool KeepSpelling =
            Variable.KeepSpelling && Settings.PreserveFunctionNames && IsIdentifier(Variable.OriginalName);
        return KeepSpelling ? Variable.OriginalName : ToCase(Variable.OriginalName, Settings.Casing);
    }

    bool HasNoRealName(const Symbol &Variable) const
    {
        if (IsNumberedName(Variable.Name, "Value"))
            return true;
        if (Variable.IsParameter && !Variable.IsDebugName && IsNumberedName(Variable.Name, "Argument"))
            return true;
        if (Settings.Naming == VariableNaming::Generic)
            return true;
        return Settings.Naming == VariableNaming::Debug && !Variable.IsDebugName && !Variable.KeepSpelling;
    }

    std::string NumberedName(const Symbol &Variable, const std::set<std::string> &Used, Counters &Last) const
    {
        std::string Prefix = Settings.LocalPrefix;
        if (Variable.IsParameter)
            Prefix = Settings.ArgumentPrefix;
        else if (Settings.UseTypeNames && !Variable.TypeName.empty())
            Prefix = Variable.TypeName;
        Prefix = ToCase(Prefix, Settings.Casing);

        std::string Name;
        do
            Name = Prefix + std::to_string(++Last.Numbered[Prefix]);
        while (Used.contains(Name));
        return Name;
    }

    std::string FreeName(const Symbol &Variable, const std::set<std::string> &Used, Counters &Last) const
    {
        std::string Base = BaseName(Variable);
        if (Variable.OriginalName == "self" && !Variable.IsDebugName && Used.contains(Base))
            Base = ToCase("Object", Settings.Casing);
        if (!Used.contains(Base))
            return Base;

        bool HasDigit = Base.find_first_of("0123456789") != std::string::npos;
        bool LooksLikeType = Base == "Vector" || Base == "Color";
        std::string Prefix = HasDigit || LooksLikeType ? Base + "_" : Base;
        unsigned &Number = Last.Repeated[Base];
        Number = std::max(Number, 2u);

        std::string Name;
        do
            Name = Prefix + std::to_string(Number++);
        while (Used.contains(Name));
        return Name;
    }
};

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
    NameAssigner(Program).AssignNames(Source);
    std::string Output = ReplacePlaceholders(Source, Program.Symbols, Locators, Program.Settings.MaxOutputBytes);
    return RestoreInterpolatedStrings(FormatTables(std::move(Output), Program.Settings));
}
}
