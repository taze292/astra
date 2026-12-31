#include "Bytecode.hpp"
#include "CodeLayout.hpp"
#include "ControlFlowSimplifier.hpp"
#include "FunctionDecompiler.hpp"
#include "LoopJumps.hpp"
#include "Optimizations.hpp"
#include "OutputWriter.hpp"
#include "ProgramState.hpp"

#include <charconv>
#include <chrono>

namespace Astra
{
namespace
{
using Clock = std::chrono::steady_clock;

double Milliseconds(Clock::time_point Start, Clock::time_point End)
{
    return std::chrono::duration<double, std::milli>(End - Start).count();
}

std::string HeaderText(unsigned BytecodeVersion, double Seconds)
{
    char Time[64];
    const auto End = std::to_chars(Time, Time + sizeof(Time), Seconds, std::chars_format::fixed, 6).ptr;
    return "-- Decompiled with Astra | Bytecode Version: " + std::to_string(BytecodeVersion) +
           "\n-- Time taken: " + std::string(Time, End) + "s\n\n";
}

Result DecompileOnce(std::string_view Bytecode, const Options &Settings, bool Simplify, bool &IsSimplified)
{
    const auto Start = Clock::now();
    Chunk Parsed = ReadBytecode(Bytecode, Settings);
    RestoreCodeLayout(Parsed, Settings.MaxAnalysisWork, Simplify);
    IsSimplified = Simplify && SimplifyControlFlow(Parsed, Settings.MaxAnalysisWork);
    RestoreLoopJumps(Parsed);
    if (Settings.UndoOptimizations)
        UndoOptimizations(Parsed, Settings);
    if (Simplify && RemoveUnreadCode(Parsed, Settings.MaxAnalysisWork))
    {
        IsSimplified = true;
        RestoreLoopJumps(Parsed);
    }
    const auto Decoded = Clock::now();

    ProgramState Program(Parsed, Settings);
    FunctionDecompiler Main(Program, Parsed.MainPrototype, {}, 0);
    const std::string Source = Main.WriteBody();
    const auto Reconstructed = Clock::now();

    Result &Output = Program.Output;
    Output.Source = WriteOutput(Program, Source);
    const auto Finished = Clock::now();
    if (Settings.IncludeHeader)
        Output.Source.insert(0, HeaderText(Parsed.Version, Milliseconds(Start, Finished) / 1000));
    if (Output.Source.size() > Settings.MaxOutputBytes)
        throw Error("Generated source exceeds output limit");

    Output.BytecodeVersion = Parsed.Version;
    Output.TypeVersion = Parsed.TypeVersion;
    Output.FunctionCount = Parsed.Prototypes.size();
    Output.Encoding = Parsed.Encoding;
    Output.Stats.DecodeMilliseconds = Milliseconds(Start, Decoded);
    Output.Stats.ReconstructionMilliseconds = Milliseconds(Decoded, Reconstructed);
    Output.Stats.FinalizationMilliseconds = Milliseconds(Reconstructed, Finished);
    Output.Stats.InputBytes = Bytecode.size();
    Output.Stats.SymbolCount = Program.Symbols.size();
    Output.Stats.AnalysisWork = Settings.MaxAnalysisWork - Program.Budget.Remaining;
    for (const auto &Proto : Parsed.Prototypes)
        Output.Stats.InstructionCount += Proto.Instructions.size();
    return std::move(Output);
}
}

Result Decompile(std::string_view Bytecode, const Options &Settings)
{
    ValidateOptions(Settings);

    bool IsSimplified = false;
    try
    {
        return DecompileOnce(Bytecode, Settings, Settings.SimplifyControlFlow, IsSimplified);
    }
    catch (const Error &)
    {
        if (!IsSimplified)
            throw;
    }
    return DecompileOnce(Bytecode, Settings, false, IsSimplified);
}
}
