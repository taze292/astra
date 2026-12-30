#include "Astra/Decompiler.hpp"
#include "Cases/CleanupCases.hpp"
#include "Cases/ControlFlowCases.hpp"
#include "Cases/EvaluationCases.hpp"
#include "Cases/GeneratedCases.hpp"
#include "Cases/HandwrittenBytecodeCases.hpp"
#include "Cases/JumpIslandCases.hpp"
#include "Cases/LoopCaptureCases.hpp"
#include "Cases/NumericCoercionCases.hpp"
#include "Cases/OpenCallCases.hpp"
#include "Cases/ScopeCases.hpp"
#include "Cases/SharedConditionCases.hpp"
#include "Cases/StatementCases.hpp"
#include "Cases/StructureCases.hpp"
#include "Cases/ThreadedLoopCases.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"
#include "ToolSupport.hpp"

#include <algorithm>
#include <iterator>
#include <set>

namespace Astra::Tests
{
namespace
{
std::string CaseFilter;

// Settings and lists of cases

struct Variant
{
    std::string Name;
    unsigned OptimizationPasses;
    bool UseStateMachine;
    bool UseNativeCaptures;
    bool UseTabs;
};

const Variant Variants[] = {
    {"no cleanup", 0, false, true, false},      {"normal", 5, false, true, true},
    {"state machine", 5, true, true, false},    {"no cleanup, boxed captures", 0, false, false, true},
    {"boxed captures", 5, false, false, false}, {"state machine, boxed captures", 5, true, false, true},
};

template <typename Case> void Append(std::vector<Case> &All, std::vector<Case> More)
{
    std::move(More.begin(), More.end(), std::back_inserter(All));
}

template <typename Case> void RunMatching(const std::vector<Case> &All, void (*Test)(const Case &))
{
    Tools::RunInParallel(All.size(), Tools::DefaultThreadCount(),
                         [&](std::size_t Index)
                         {
                             if (Contains(All[Index].Name, CaseFilter))
                                 Test(All[Index]);
                         });
}

bool StartsWithAny(const std::string &Name, std::initializer_list<std::string_view> Beginnings)
{
    return std::any_of(Beginnings.begin(), Beginnings.end(),
                       [&](std::string_view Beginning) { return Name.starts_with(Beginning); });
}

// What the output has to look like

bool NeedsNoStateMachine(const std::string &Name)
{
    const std::set<std::string> Names = {
        "loader_closed_captures_then_reused_loop_registers",
        "bytecode_closed_capture_reused_by_loop",
        "bytecode_compound_conditional_latches",
    };
    return Names.contains(Name) ||
           StartsWithAny(Name, {"long_", "universal_", "bytecode_threaded_", "bytecode_predicate_dag_"});
}

bool NeedsNoBoxes(const std::string &Name, const Variant &Used)
{
    const std::set<std::string> Names = {
        "universal_open_captures_share_loop_identity",
        "universal_closed_outer_open_inner_captures",
        "universal_literal_prefix_before_open_capture",
    };
    return Name == "loader_shared_counter_callbacks" || (Used.UseNativeCaptures && Names.contains(Name));
}

bool NeedsSimpleCalls(const std::string &Name)
{
    const std::set<std::string> Names = {"open_method_nil_holes", "open_method_zero_results",
                                         "open_method_nested_results", "open_method_forward_varargs"};
    return Names.contains(Name);
}

void CheckReadability(const std::string &Name, const Variant &Used, const Result &Output, std::size_t OriginalSize)
{
    if (NeedsNoStateMachine(Name))
        Check(Output.StateMachineFunctions == 0, "Needs a state machine");
    if (NeedsNoBoxes(Name, Used))
        Check(!Contains(Output.Source, "[1] }"), "A captured variable became a table");
    if (NeedsSimpleCalls(Name))
    {
        Check(!Contains(Output.Source, "CallArguments") && !Contains(Output.Source, "ResultBase"),
              "A simple call collects its arguments in a table");
        Check(Output.Source.size() < 8 * OriginalSize, "The result is far too long");
    }
}

void TestVariant(const std::string &Name, const std::string &Bytecode, const std::string &Expected, const Variant &Used,
                 bool IsHandwritten, std::size_t OriginalSize)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeFunctionLocators = false;
    Settings.OptimizationPasses = Used.OptimizationPasses;
    Settings.ForceStateMachine = Used.UseStateMachine;
    Settings.NativeCaptures = Used.UseNativeCaptures;
    Settings.UseTabs = Used.UseTabs;
    Settings.AllowFallback = IsHandwritten || Used.UseStateMachine;
    Settings.StrictChecks = !IsHandwritten;

    const Result Output = Decompile(Bytecode, Settings);
    try
    {
        if (!Used.UseStateMachine)
            CheckReadability(Name, Used, Output, OriginalSize);
        const std::string Actual = RunBytecode(CompileLuau(Output.Source, 0, 0));
        Check(Actual == Expected, "Expected " + Expected + "\nbut got  " + Actual);
        const Result Again = Decompile(Bytecode, Settings);
        Check(Again.Source == Output.Source && Again.Diagnostics == Output.Diagnostics,
              "Decompiling twice gives different results");
    }
    catch (const std::exception &Failure)
    {
        throw std::runtime_error(std::string(Failure.what()) + "\nOriginal instructions:\n" +
                                 Disassemble(Bytecode, Settings) + "\nDecompiled:\n" + Output.Source);
    }

    if (!Used.UseStateMachine && Output.StateMachineFunctions != 0)
    {
        Settings.AllowFallback = false;
        CheckFails([&]() { Decompile(Bytecode, Settings); }, "structuring failed");
    }
}

// The tests

void TestSource(const SourceCase &Case)
{
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 2})
        {
            const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
            const std::string Expected = RunBytecode(Bytecode);
            for (const auto &Used : Variants)
                if (Used.UseNativeCaptures)
                    RunTest(Case.Name + " (optimization " + std::to_string(Optimization) + ", debug " +
                                std::to_string(Debug) + ", " + Used.Name + ")",
                            [&]() { TestVariant(Case.Name, Bytecode, Expected, Used, false, Case.Source.size()); });
        }
}

void TestBytecode(const BytecodeCase &Case)
{
    RunTest(Case.Name, [&]() { Check(RunBytecode(Case.Bytecode) == Case.Expected, "The test case itself is wrong"); });
    for (const auto &Used : Variants)
        RunTest(Case.Name + " (" + Used.Name + ")",
                [&]() { TestVariant(Case.Name, Case.Bytecode, Case.Expected, Used, true, Case.Bytecode.size()); });
}
}

void SetCaseFilter(const char *Text)
{
    CaseFilter = Text;
}

void TestControlFlow()
{
    std::vector<SourceCase> Sources = EvaluationCases;
    Append(Sources, OpenCallCases);
    Append(Sources, ControlFlowCases());
    Append(Sources, StructureCases());
    Append(Sources, CleanupCases);
    Append(Sources, StatementCases);
    Append(Sources, ScopeCases());
    Append(Sources, LoopCaptureCases());
    Append(Sources, GeneratedCases());
    RunMatching(Sources, TestSource);

    std::vector<BytecodeCase> Bytecodes = HandwrittenBytecodeCases();
    Append(Bytecodes, JumpIslandCases());
    Append(Bytecodes, ThreadedLoopCases());
    Append(Bytecodes, NumericCoercionCases());
    Append(Bytecodes, SharedConditionCases());
    RunMatching(Bytecodes, TestBytecode);
}
}
