#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace Astra
{
// Options

enum class OpcodeEncoding
{
    Plain,
    Roblox,
    Auto
};

enum class VariableCase
{
    Pascal,
    Camel,
    Snake,
    Preserve
};

enum class VariableNaming
{
    Inferred,
    Debug,
    Generic
};

struct Options
{
    OpcodeEncoding Encoding = OpcodeEncoding::Auto;
    bool LegacyClassOpcodes = false;
    bool StrictChecks = true;

    VariableCase Casing = VariableCase::Pascal;
    VariableNaming Naming = VariableNaming::Inferred;
    bool UseTypeNames = true;
    bool PreserveFunctionNames = true;
    bool InferMemberNames = true;
    bool InferCallNames = true;
    std::string LocalPrefix = "Value";
    std::string ArgumentPrefix = "Argument";

    bool IncludeHeader = true;
    bool IncludeLineComments = true;
    bool IncludeUpvalueComments = true;
    bool IncludeUpvalueIndexes = true;
    bool IncludeFunctionLocators = true;
    bool IncludeGcLocators = true;
    bool IncludeRequireLocators = true;
    std::string FilterLineField = "Line";
    std::string ModulePath;

    unsigned IndentWidth = 4;
    bool UseTabs = false;
    bool GroupSpacing = true;
    unsigned BlankLinesBetweenGroups = 1;
    bool SpaceInsideTableBraces = true;
    bool CompactUpvalues = false;
    bool CompactArrays = true;

    bool NativeCaptures = true;
    bool MethodSyntax = true;
    std::string VectorConstructor = "Vector3.new";
    bool SimplifyControlFlow = true;
    unsigned OptimizationPasses = 5;
    bool AllowFallback = false;
    bool ForceStateMachine = false;
    bool PreserveRegisters = false;
    bool UndoOptimizations = true;

    unsigned MaxNesting = 128;
    std::size_t MaxAnalysisCells = 16000000;
    std::size_t MaxAnalysisWork = 128000000;
    std::size_t MaxInputBytes = 64 * 1024 * 1024;
    std::size_t MaxOutputBytes = 64 * 1024 * 1024;
};

// Results and errors

struct Statistics
{
    double DecodeMilliseconds = 0;
    double ReconstructionMilliseconds = 0;
    double FinalizationMilliseconds = 0;
    std::size_t InputBytes = 0;
    std::size_t InstructionCount = 0;
    std::size_t SymbolCount = 0;
    std::size_t AnalysisWork = 0;
};

struct Result
{
    std::string Source;
    std::vector<std::string> Diagnostics;
    unsigned BytecodeVersion = 0;
    unsigned TypeVersion = 0;
    std::size_t FunctionCount = 0;
    std::size_t StateMachineFunctions = 0;
    OpcodeEncoding Encoding = OpcodeEncoding::Plain;
    Statistics Stats;
};

class Error : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// Decompiling

Result Decompile(std::string_view Bytecode, const Options &Settings = {});

std::string Disassemble(std::string_view Bytecode, const Options &Settings = {});

// Setting options by name

std::string_view CanonicalOptionKey(std::string_view Key);
void ApplyOption(Options &Settings, std::string_view Key, std::string_view Value);

void ValidateOptions(const Options &Settings);

// Many files at the same time

struct BatchResult
{
    Result Output;
    std::string Failure;

    bool Succeeded() const
    {
        return Failure.empty();
    }
};

std::vector<BatchResult> DecompileBatch(std::span<const std::string_view> Inputs, const Options &Settings = {},
                                        unsigned Workers = 1);
}
