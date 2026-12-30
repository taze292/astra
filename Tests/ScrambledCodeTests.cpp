#include "Astra/Decompiler.hpp"
#include "Cases/ClassCases.hpp"
#include "Cases/ControlFlowCases.hpp"
#include "Cases/EvaluationCases.hpp"
#include "Cases/GeneratedCases.hpp"
#include "Cases/LoopCaptureCases.hpp"
#include "Cases/OpenCallCases.hpp"
#include "Cases/RandomGraphCases.hpp"
#include "Cases/ScopeCases.hpp"
#include "Cases/StatementCases.hpp"
#include "Cases/StructureCases.hpp"
#include "CodeScrambler.hpp"
#include "LuauFlags.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"
#include "ToolSupport.hpp"

#include <iterator>

namespace Astra::Tests
{
namespace
{
struct Scramble
{
    const char *Name;
    ScrambleSettings Settings;
};

const Scramble Scrambles[] = {
    {"extra jumps", {false, 60, 0}}, {"moved blocks", {true, 0, 0}}, {"moved blocks and extra jumps", {true, 40, 0}},
    {"dead jumps", {false, 0, 90}},  {"everything", {true, 70, 70}},
};

constexpr unsigned GraphsPerKind = 150;

// Running the original and the result

void CheckResult(const std::string &Bytecode, const std::string &Expected, unsigned Passes, bool Simplifies)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeFunctionLocators = false;
    Settings.OptimizationPasses = Passes;
    Settings.StrictChecks = false;
    Settings.SimplifyControlFlow = Simplifies;
    std::string Source;
    try
    {
        const Result Output = Decompile(Bytecode, Settings);
        Source = Output.Source;
        Check(Output.StateMachineFunctions == 0, "Needs a state machine");
        const std::string Actual = RunBytecode(CompileLuau(Source, 0, 0));
        Check(Actual == Expected, "Expected " + Expected + "\nbut got  " + Actual);
        Check(Decompile(Bytecode, Settings).Source == Source, "Decompiling twice gives different results");
    }
    catch (const std::exception &Failure)
    {
        throw std::runtime_error(std::string(Failure.what()) + "\nOriginal instructions:\n" +
                                 Disassemble(Bytecode, Settings) + "\nDecompiled:\n" + Source);
    }
}

void TestModes(const std::string &Name, const std::string &Bytecode, const std::string &Expected)
{
    for (unsigned Passes : {0u, 5u})
        RunTest(Name + (Passes ? "" : " (no cleanup)"), [&]() { CheckResult(Bytecode, Expected, Passes, true); });
    RunTest(Name + " (not simplified)", [&]() { CheckResult(Bytecode, Expected, 5, false); });
}

// The tests

void TestScrambled(const SourceCase &Case, unsigned Index)
{
    for (int Optimization : {0, 1, 2})
    {
        const std::string Original = CompileLuau(Case.Source, Optimization, 0);
        const std::string Expected = RunBytecode(Original);
        for (const auto &Current : Scrambles)
        {
            const std::string Name =
                Case.Name + " (" + Current.Name + ", optimization " + std::to_string(Optimization) + ")";
            RunTest(Name,
                    [&]()
                    {
                        const std::string Bytecode =
                            ScrambleBytecode(Original, Index * 3 + unsigned(Optimization), Current.Settings);
                        Check(RunBytecode(Bytecode) == Expected, "The scrambled code itself is wrong");
                        TestModes(Name, Bytecode, Expected);
                    });
        }
    }
}

template <typename Case> void Append(std::vector<Case> &All, std::vector<Case> More)
{
    std::move(More.begin(), More.end(), std::back_inserter(All));
}
}

void TestScrambledCode()
{
    if (Tools::ClassFlags::AreAvailable())
    {
        const Tools::ClassFlags WithClasses;
        for (unsigned Index = 0; Index < ClassCases.size(); ++Index)
            TestScrambled(ClassCases[Index], Index);
    }

    std::vector<SourceCase> Sources = EvaluationCases;
    Append(Sources, OpenCallCases);
    Append(Sources, ControlFlowCases());
    Append(Sources, StructureCases());
    Append(Sources, StatementCases);
    Append(Sources, ScopeCases());
    Append(Sources, LoopCaptureCases());
    Append(Sources, GeneratedCases());
    Tools::RunInParallel(Sources.size(), Tools::DefaultThreadCount(),
                         [&](std::size_t Index) { TestScrambled(Sources[Index], unsigned(Index)); });
}

void TestRandomGraphs()
{
    Tools::RunInParallel(std::size(RandomGraphs) * GraphsPerKind, Tools::DefaultThreadCount(),
                         [&](std::size_t Index)
                         {
                             const auto &Kind = RandomGraphs[Index / GraphsPerKind];
                             const BytecodeCase Case = MakeRandomGraph(Kind, std::uint32_t(Index));
                             TestModes(Case.Name, Case.Bytecode, RunBytecode(Case.Bytecode));
                         });
}
}
