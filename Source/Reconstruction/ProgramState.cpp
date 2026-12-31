#include "ProgramState.hpp"

#include "Identifiers.hpp"
#include "Placeholders.hpp"

namespace Astra
{
bool HasNoName(const Symbol &Variable)
{
    return !Variable.IsDebugName && !Variable.KeepSpelling && !Variable.IsParameter &&
           (Variable.OriginalName == "Value" || IsNumberedName(Variable.OriginalName, "Value"));
}

ProgramState::ProgramState(const Chunk &Bytecode, const Options &Settings)
    : Bytecode(Bytecode), Settings(Settings), Budget{Settings.MaxAnalysisWork}
{
    for (const auto &Proto : Bytecode.Prototypes)
        for (const auto &Instr : Proto.Instructions)
        {
            if (Instr.Op == Opcode::NameCall)
                MethodNames.insert(Proto.Constants[Instr.Aux].Text);
            if (Instr.Op == Opcode::GetGlobal || Instr.Op == Opcode::SetGlobal)
                GlobalNames.insert(Proto.Constants[Instr.Aux].Text);
            if (Instr.Op == Opcode::GetImport)
                GlobalNames.insert(Proto.Constants[(Instr.Aux >> 20) & 1023].Text);
        }

    for (const char *Name :
         {"game", "workspace", "script", "math", "string", "table", "coroutine", "vector", "integer", "getfenv",
          "setmetatable", "next", "type", "select", "error", "tonumber", "getmetatable", "rawget"})
        GlobalNames.insert(Name);
    GlobalNames.insert(Settings.VectorConstructor.substr(0, Settings.VectorConstructor.find('.')));
}

unsigned ProgramState::AddSymbol(std::string Name, unsigned Owner, const SymbolTraits &Traits)
{
    unsigned SymbolId = unsigned(Symbols.size());
    Symbol Added;
    static_cast<SymbolTraits &>(Added) = Traits;
    Added.Owner = Owner;
    Symbols.push_back(std::move(Added));

    SetName(SymbolId, std::move(Name), Traits.KeepSpelling);
    Symbols[SymbolId].IsDebugName = Traits.IsDebugName;
    return SymbolId;
}

void ProgramState::SetName(unsigned SymbolId, std::string Name, bool KeepSpelling)
{
    auto &Target = Symbols[SymbolId];
    Target.OriginalName = Name;
    if (IsNumberedName(Name, "Value"))
        Target.Name = "Value" + std::to_string(++NumberedValues);
    else
        Target.Name = KeepSpelling && IsIdentifier(Name) ? Name : ToPascalCase(Name);
    Target.KeepSpelling = KeepSpelling;
    Target.IsDebugName = false;
}

void ProgramState::CopyName(unsigned TargetId, unsigned SourceId)
{
    const auto &Source = Symbols[SourceId];
    auto &Target = Symbols[TargetId];
    Target.Name = Source.Name;
    Target.OriginalName = Source.OriginalName;
    Target.KeepSpelling = Source.KeepSpelling;
    Target.IsDebugName = Source.IsDebugName;
}

bool ProgramState::UseSelf(unsigned SymbolId, const std::string &FunctionText)
{
    auto IsNamedSelf = [](const Symbol &Variable)
    {
        return Variable.OriginalName == "self" || Variable.OriginalName == "Self";
    };
    auto &Variable = Symbols[SymbolId];
    if (!Variable.IsParameter || !IsNamedSelf(Variable) || GlobalNames.contains("self"))
        return false;
    for (unsigned OtherId : FindSymbols(FunctionText))
        if (OtherId != SymbolId && Symbols[OtherId].Owner != Variable.Owner && IsNamedSelf(Symbols[OtherId]))
            return false;
    Variable.IsSelf = true;
    return true;
}

std::size_t ProgramState::LengthWithNames(const std::string &Text) const
{
    std::size_t Length = Text.size();
    for (unsigned SymbolId : FindSymbols(Text))
        Length = Length - SymbolPlaceholder(SymbolId).size() + Symbols[SymbolId].Name.size();
    return Length;
}

bool ProgramState::ShouldFindExports() const
{
    return Settings.IncludeLineComments && Settings.IncludeFunctionLocators && Settings.IncludeRequireLocators &&
           !Settings.ModulePath.empty();
}

void ProgramState::SpendOutput(std::size_t Characters)
{
    GeneratedCharacters += Characters;
    if (GeneratedCharacters > Settings.MaxOutputBytes * 8)
        throw Error("Source reconstruction exceeds output/work limit");
}
}
