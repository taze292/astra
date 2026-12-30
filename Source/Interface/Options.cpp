#include "Astra/Decompiler.hpp"

#include <algorithm>
#include <charconv>
#include <functional>

namespace Astra
{
namespace
{
// Reading values

bool IsLetter(char Character)
{
    return (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z') || Character == '_';
}

bool IsDigit(char Character)
{
    return Character >= '0' && Character <= '9';
}

unsigned ParseInteger(std::string_view Text)
{
    unsigned Value = 0;
    const char *TextEnd = Text.data() + Text.size();
    auto [ParsedEnd, Problem] = std::from_chars(Text.data(), TextEnd, Value);
    if (Problem != std::errc{} || ParsedEnd != TextEnd)
        throw Error("Expected an unsigned decimal integer");
    return Value;
}

bool ParseBoolean(std::string_view Text)
{
    if (Text == "true")
        return true;
    if (Text == "false")
        return false;
    throw Error("Expected true or false");
}

std::string Lowercase(std::string_view Text)
{
    std::string Result(Text);
    for (char &Character : Result)
        if (Character >= 'A' && Character <= 'Z')
            Character = char(Character - 'A' + 'a');
    return Result;
}

// Options with special values

void SetEncoding(Options &Settings, std::string_view Text)
{
    std::string Value = Lowercase(Text);
    if (Value == "auto")
        Settings.Encoding = OpcodeEncoding::Auto;
    else if (Value == "plain")
        Settings.Encoding = OpcodeEncoding::Plain;
    else if (Value == "roblox")
        Settings.Encoding = OpcodeEncoding::Roblox;
    else
        throw Error("Encoding must be auto, plain, or roblox");
}

void SetCasing(Options &Settings, std::string_view Text)
{
    std::string Value = Lowercase(Text);
    if (Value == "pascal" || Value == "pascalcase")
        Settings.Casing = VariableCase::Pascal;
    else if (Value == "camel" || Value == "camelcase")
        Settings.Casing = VariableCase::Camel;
    else if (Value == "snake" || Value == "snake_case" || Value == "snakecase")
        Settings.Casing = VariableCase::Snake;
    else if (Value == "preserve")
        Settings.Casing = VariableCase::Preserve;
    else
        throw Error("Casing must be pascal, camel, snake, or preserve");
}

void SetNaming(Options &Settings, std::string_view Text)
{
    std::string Value = Lowercase(Text);
    if (Value == "inferred")
        Settings.Naming = VariableNaming::Inferred;
    else if (Value == "debug")
        Settings.Naming = VariableNaming::Debug;
    else if (Value == "generic")
        Settings.Naming = VariableNaming::Generic;
    else
        throw Error("Naming must be inferred, debug, or generic");
}

void SetMetadata(Options &Settings, std::string_view Text)
{
    bool Enabled = ParseBoolean(Text);
    Settings.IncludeHeader = Enabled;
    Settings.IncludeLineComments = Enabled;
    Settings.IncludeUpvalueComments = Enabled;
    Settings.IncludeUpvalueIndexes = Enabled;
    Settings.IncludeFunctionLocators = Enabled;
    Settings.IncludeGcLocators = Enabled;
    Settings.IncludeRequireLocators = Enabled;
}

void SetParity(Options &Settings, std::string_view Text)
{
    Settings.PreserveRegisters = ParseBoolean(Text);
    if (!Settings.PreserveRegisters)
        return;
    SetMetadata(Settings, "false");
    Settings.CompactArrays = false;
    Settings.SimplifyControlFlow = false;
    Settings.Naming = VariableNaming::Debug;
    Settings.Casing = VariableCase::Preserve;
    Settings.AllowFallback = false;
    Settings.UndoOptimizations = false;
    Settings.ForceStateMachine = false;
}

using OptionSetter = std::function<void(Options &, std::string_view)>;

// The table of options

OptionSetter Boolean(bool Options::*Field)
{
    return [Field](Options &Settings, std::string_view Value)
    {
        Settings.*Field = ParseBoolean(Value);
    };
}

template <typename Number> OptionSetter Integer(Number Options::*Field)
{
    return [Field](Options &Settings, std::string_view Value)
    {
        Settings.*Field = ParseInteger(Value);
    };
}

OptionSetter Text(std::string Options::*Field)
{
    return [Field](Options &Settings, std::string_view Value)
    {
        Settings.*Field = Value;
    };
}

struct OptionEntry
{
    std::string_view Name;
    std::string_view CommandName;
    OptionSetter Set;
};

const OptionEntry OptionTable[] = {
    {"Encoding", "encoding", SetEncoding},
    {"LegacyClassOpcodes", "legacy-class-opcodes", Boolean(&Options::LegacyClassOpcodes)},
    {"StrictChecks", "strict-checks", Boolean(&Options::StrictChecks)},

    {"Casing", "casing", SetCasing},
    {"Naming", "naming", SetNaming},
    {"UseTypeNames", "type-names", Boolean(&Options::UseTypeNames)},
    {"PreserveFunctionNames", "preserve-function-names", Boolean(&Options::PreserveFunctionNames)},
    {"InferMemberNames", "infer-members", Boolean(&Options::InferMemberNames)},
    {"InferCallNames", "infer-calls", Boolean(&Options::InferCallNames)},
    {"LocalPrefix", "local-prefix", Text(&Options::LocalPrefix)},
    {"ArgumentPrefix", "argument-prefix", Text(&Options::ArgumentPrefix)},

    {"Metadata", "metadata", SetMetadata},
    {"IncludeHeader", "header", Boolean(&Options::IncludeHeader)},
    {"IncludeLineComments", "lines", Boolean(&Options::IncludeLineComments)},
    {"IncludeUpvalueComments", "upvalues", Boolean(&Options::IncludeUpvalueComments)},
    {"IncludeUpvalueIndexes", "upvalue-indexes", Boolean(&Options::IncludeUpvalueIndexes)},
    {"IncludeFunctionLocators", "locators", Boolean(&Options::IncludeFunctionLocators)},
    {"IncludeGcLocators", "gc-locators", Boolean(&Options::IncludeGcLocators)},
    {"IncludeRequireLocators", "require-locators", Boolean(&Options::IncludeRequireLocators)},
    {"FilterLineField", "filter-line", Text(&Options::FilterLineField)},
    {"ModulePath", "module-path", Text(&Options::ModulePath)},

    {"IndentWidth", "indent", Integer(&Options::IndentWidth)},
    {"UseTabs", "use-tabs", Boolean(&Options::UseTabs)},
    {"GroupSpacing", "group-spacing", Boolean(&Options::GroupSpacing)},
    {"BlankLinesBetweenGroups", "blank-lines-between-groups", Integer(&Options::BlankLinesBetweenGroups)},
    {"SpaceInsideTableBraces", "space-inside-table-braces", Boolean(&Options::SpaceInsideTableBraces)},
    {"CompactUpvalues", "compact-upvalues", Boolean(&Options::CompactUpvalues)},
    {"CompactArrays", "compact-arrays", Boolean(&Options::CompactArrays)},

    {"NativeCaptures", "native-captures", Boolean(&Options::NativeCaptures)},
    {"MethodSyntax", "method-syntax", Boolean(&Options::MethodSyntax)},
    {"VectorConstructor", "vector-constructor", Text(&Options::VectorConstructor)},
    {"SimplifyControlFlow", "simplify-control-flow", Boolean(&Options::SimplifyControlFlow)},
    {"OptimizationPasses", "optimization-passes", Integer(&Options::OptimizationPasses)},
    {"AllowFallback", "fallback", Boolean(&Options::AllowFallback)},
    {"ForceStateMachine", "state-machine", Boolean(&Options::ForceStateMachine)},
    {"PreserveRegisters", "preserve-registers", Boolean(&Options::PreserveRegisters)},
    {"UndoOptimizations", "undo-optimizations", Boolean(&Options::UndoOptimizations)},
    {"Parity", "parity", SetParity},

    {"MaxNesting", "max-nesting", Integer(&Options::MaxNesting)},
    {"MaxAnalysisCells", "max-analysis-cells", Integer(&Options::MaxAnalysisCells)},
    {"MaxAnalysisWork", "max-analysis-work", Integer(&Options::MaxAnalysisWork)},
    {"MaxInputBytes", "max-input-bytes", Integer(&Options::MaxInputBytes)},
    {"MaxOutputBytes", "max-output-bytes", Integer(&Options::MaxOutputBytes)},
};

const OptionEntry &FindOption(std::string_view Key)
{
    for (const auto &Entry : OptionTable)
        if (Key == Entry.Name || Key == Entry.CommandName)
            return Entry;
    throw Error("Unknown option: " + std::string(Key));
}

// Checking values

void ValidatePrefix(const std::string &Prefix)
{
    bool IsValid = !Prefix.empty() && Prefix.size() <= 32 && IsLetter(Prefix.front()) &&
                   std::all_of(Prefix.begin(), Prefix.end(),
                               [](char Character) { return IsLetter(Character) || IsDigit(Character); });
    if (!IsValid)
        throw Error("Naming prefixes must be ASCII identifiers of 1..32 characters");
}

void ValidateVectorConstructor(const std::string &Path)
{
    bool IsValid = !Path.empty() && Path.size() <= 64;
    bool AtNameStart = true;
    for (char Character : Path)
    {
        if (Character == '.' && !AtNameStart)
            AtNameStart = true;
        else if (IsLetter(Character) || (!AtNameStart && IsDigit(Character)))
            AtNameStart = false;
        else
            IsValid = false;
    }
    if (!IsValid || AtNameStart)
        throw Error("Vector constructor must be a dotted identifier path such as Vector3.new");
}

void ValidateRange(std::size_t Value, std::size_t Minimum, std::size_t Maximum, const char *Message)
{
    if (Value < Minimum || Value > Maximum)
        throw Error(Message);
}
}

// Functions for other files

std::string_view CanonicalOptionKey(std::string_view Key)
{
    return FindOption(Key).CommandName;
}

void ApplyOption(Options &Settings, std::string_view Key, std::string_view Value)
{
    FindOption(Key).Set(Settings, Value);
}

void ValidateOptions(const Options &Settings)
{
    ValidatePrefix(Settings.LocalPrefix);
    ValidatePrefix(Settings.ArgumentPrefix);

    if (Settings.Encoding != OpcodeEncoding::Auto && Settings.Encoding != OpcodeEncoding::Plain &&
        Settings.Encoding != OpcodeEncoding::Roblox)
        throw Error("Invalid opcode encoding");
    if (Settings.Casing != VariableCase::Pascal && Settings.Casing != VariableCase::Camel &&
        Settings.Casing != VariableCase::Snake && Settings.Casing != VariableCase::Preserve)
        throw Error("Invalid variable casing");
    if (Settings.Naming != VariableNaming::Inferred && Settings.Naming != VariableNaming::Debug &&
        Settings.Naming != VariableNaming::Generic)
        throw Error("Invalid variable naming");

    if (Settings.FilterLineField != "Line" && Settings.FilterLineField != "StartLine")
        throw Error("Filter field must be Line or StartLine");
    ValidateVectorConstructor(Settings.VectorConstructor);
    bool HasSpecialCharacter = std::any_of(Settings.ModulePath.begin(), Settings.ModulePath.end(),
                                           [](unsigned char Character) { return Character < 32 || Character >= 127; });
    if (Settings.ModulePath.size() > 8192 || HasSpecialCharacter)
        throw Error("Module path must be a single-line ASCII expression with escaped names (maximum 8192 bytes)");

    constexpr std::size_t MaxBytes = 256 * 1024 * 1024;
    const char *ByteLimitMessage = "Input/output limits must be between 1 byte and 256 MiB";
    ValidateRange(Settings.IndentWidth, 1, 16, "Indent width must be between 1 and 16");
    ValidateRange(Settings.BlankLinesBetweenGroups, 0, 3, "Blank lines between groups must be between 0 and 3");
    ValidateRange(Settings.OptimizationPasses, 0, 8, "Optimization passes must be between 0 and 8");
    ValidateRange(Settings.MaxNesting, 1, 128, "Max nesting must be between 1 and 128");
    ValidateRange(Settings.MaxAnalysisCells, 1, 64000000, "Max analysis cells must be between 1 and 64000000");
    ValidateRange(Settings.MaxAnalysisWork, 1, 256000000, "Max analysis work must be between 1 and 256000000");
    ValidateRange(Settings.MaxInputBytes, 1, MaxBytes, ByteLimitMessage);
    ValidateRange(Settings.MaxOutputBytes, 1, MaxBytes, ByteLimitMessage);

    if (Settings.ForceStateMachine && !Settings.AllowFallback)
        throw Error("Forced state machine conflicts with disabled fallback");
}
}
