#include "NameAssigner.hpp"

#include "Identifiers.hpp"
#include "NameScopes.hpp"

#include <algorithm>
#include <ranges>
#include <unordered_map>

namespace Astra
{
namespace
{
class NameAssigner
{
public:
    explicit NameAssigner(ProgramState &Program) : Program(Program), Settings(Program.Settings) {}

    void Run(const std::string &Source)
    {
        ScopedSymbols Found = FindNameScopes(Program, Source);
        Scopes = std::move(Found.Scopes);
        for (unsigned SymbolId : Found.InOrder)
        {
            const auto &Variable = Program.Symbols[SymbolId];
            SymbolsByFunction[Variable.Owner].push_back(SymbolId);
            if (Variable.IsClass)
                ClassNames.insert(BaseName(Variable));
        }
        for (const auto &[Function, SymbolIds] : SymbolsByFunction)
            AssignInFunction(Function);
    }

private:
    static constexpr unsigned MaxReusedNumber = 32;

    ProgramState &Program;
    const Options &Settings;
    std::map<unsigned, std::vector<unsigned>> SymbolsByFunction;
    using UsedNames = std::unordered_map<std::string, std::vector<NameScope>>;
    std::map<unsigned, UsedNames> NamesByFunction;
    std::map<unsigned, std::vector<unsigned>> OuterFunctions;
    std::vector<NameScope> Scopes;
    std::set<std::string> ClassNames;

    struct Counters
    {
        std::map<std::string, unsigned> Numbered;
        std::map<std::string, unsigned> Repeated;
    };

    void AssignInFunction(unsigned Function)
    {
        if (NamesByFunction.contains(Function))
            return;
        auto &Used = NamesByFunction[Function];
        std::set<unsigned> Outer;
        for (unsigned Parent : Program.ParentFunctions[Function])
        {
            AssignInFunction(Parent);
            Outer.insert(Parent);
            Outer.insert(OuterFunctions[Parent].begin(), OuterFunctions[Parent].end());
        }
        Outer.erase(Function);
        OuterFunctions[Function].assign(Outer.begin(), Outer.end());

        auto Found = SymbolsByFunction.find(Function);
        if (Found == SymbolsByFunction.end())
            return;

        for (unsigned SymbolId : Found->second)
            if (Program.Symbols[SymbolId].IsSelf)
                Used["self"].push_back({});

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
                Variable.Name = HasNoRealName(Variable) ? NumberedName(SymbolId, Last) : FreeName(SymbolId, Last);
                Used[Variable.Name].push_back(Scopes[SymbolId]);
                if (Variable.Table != None)
                    Variable.Name = Program.Symbols[Variable.Table].Name + "." + Variable.Name;
            }
        }
    }

    bool IsUsedIn(unsigned Function, const std::string &Name, const NameScope &Scope) const
    {
        const auto &Used = NamesByFunction.at(Function);
        auto Known = Used.find(Name);
        return Known != Used.end() &&
               std::ranges::any_of(Known->second, [&](const NameScope &Other) { return Other.Overlaps(Scope); });
    }

    bool IsTaken(const std::string &Name, unsigned SymbolId) const
    {
        const unsigned Function = Program.Symbols[SymbolId].Owner;
        if (Program.GlobalNames.contains(Name) || IsUsedIn(Function, Name, Scopes[SymbolId]))
            return true;
        return std::ranges::any_of(OuterFunctions.at(Function),
                                   [&](unsigned Outer) { return IsUsedIn(Outer, Name, Scopes[SymbolId]); });
    }

    void AssignClassNames(unsigned Function, const std::vector<unsigned> &SymbolIds, UsedNames &Used, Counters &Last)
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
            const bool IsFree = Previous == NameEnds.end() || Previous->second < Scopes[SymbolId].First;
            Variable.Name = IsFree && !OuterNames.contains(Name) ? Name : FreeName(SymbolId, Last);
            Used[Variable.Name].push_back({});
            NameEnds[Variable.Name] = Scopes[SymbolId].End;
        }
        for (const auto &Name : ClassNames)
            Used[Name].push_back({});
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

    std::string NumberedName(unsigned SymbolId, Counters &Last) const
    {
        const auto &Variable = Program.Symbols[SymbolId];
        std::string Prefix = Settings.LocalPrefix;
        if (Variable.IsParameter)
            Prefix = Settings.ArgumentPrefix;
        else if (Settings.UseTypeNames && !Variable.TypeName.empty())
            Prefix = Variable.TypeName;
        Prefix = ToCase(Prefix, Settings.Casing);

        std::string Name;
        do
            Name = Prefix + std::to_string(++Last.Numbered[Prefix]);
        while (IsTaken(Name, SymbolId));
        return Name;
    }

    std::string FreeName(unsigned SymbolId, Counters &Last) const
    {
        const auto &Variable = Program.Symbols[SymbolId];
        std::string Base = BaseName(Variable);
        if (Variable.OriginalName == "self" && !Variable.IsDebugName && IsTaken(Base, SymbolId))
            Base = ToCase("Object", Settings.Casing);
        if (!IsTaken(Base, SymbolId))
            return Base;

        bool HasDigit = Base.find_first_of("0123456789") != std::string::npos;
        bool LooksLikeType = Base == "Vector" || Base == "Color";
        std::string Prefix = HasDigit || LooksLikeType ? Base + "_" : Base;
        unsigned &Highest = Last.Repeated[Base];
        unsigned Number = Highest > MaxReusedNumber ? Highest : 2;

        std::string Name;
        do
            Name = Prefix + std::to_string(Number++);
        while (IsTaken(Name, SymbolId));
        Highest = std::max(Highest, Number);
        return Name;
    }
};
}

void AssignNames(ProgramState &Program, const std::string &Source)
{
    NameAssigner(Program).Run(Source);
}
}
