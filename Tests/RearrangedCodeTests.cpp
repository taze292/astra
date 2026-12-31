#include "Astra/Decompiler.hpp"
#include "BehaviorTrace.hpp"
#include "CodeScrambler.hpp"
#include "RandomScript.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"
#include "ToolSupport.hpp"

#include <atomic>
#include <iterator>
#include <vector>

namespace Astra::Tests
{
namespace
{
constexpr unsigned MaxOutputSteps = 1000000;
constexpr unsigned SmallSamples = 2000;
constexpr unsigned LargeSamples = 300;

// Scripts that lost a part or did something else

const SourceCase Cases[] = {
    {"loop_that_starts_with_continue", R"(
local B, C = "text", nil
repeat
    continue
until not (C and B ~= nil)
repeat
    if Choose(1) then continue end
    Log("body")
until not Choose(2)
return B, C
)"},
    {"earlier_value_read_in_the_other_branch", R"(
local A = 3
if Choose(1) then
    if Choose(3) or Choose(2) then
        A = (tonumber(A) or 0) + 1
    end
end
return A
)"},
    {"choice_as_one_side_of_a_condition", R"(
for Index = 1, 6 do
    if (if Choose(1) then Choose(2) else Choose(3)) or Choose(4) then
        Log("first", Index)
    end
    if (if Choose(5) then Choose(6) else Choose(7)) and Choose(8) then
        Log("second", Index)
    end
end
)"},
    {"loop_with_unknown_limits", R"(
Log(pcall(function()
    for Index = Values(2), Values(5), Values(2) do
        if Choose(1) then continue end
        Log(Index)
    end
end))
Log(pcall(function()
    local Limit = "3"
    for Index = 1, Limit do
        while Choose(2) do Log(Index) end
    end
end))
Log(pcall(function()
    local List = 5
    for Key, Item in List do
        Log(Key, Item)
    end
end))
)"},
    {"exits_across_nested_loops", R"(
local Count = 0
for Outer = 1, 4 do
    while Choose(1) do
        repeat
            Count += 1
            if Choose(2) then return "inner", Count end
            if Choose(3) then break end
        until Choose(4)
        if Choose(5) then continue end
        if Count > 9 then break end
    end
    if Choose(6) then break end
    Log(Outer, Count)
end
return Count
)"},
    {"captured_variable_changed_by_a_call", R"(
local Done = false
local function Finish() Done = true end
Log(Done)
if not Done then Finish() end
if Done then Log("done") else Log("not done") end
while not Done do Finish() end
return Done
)"},
    {"the_same_test_twice", R"(
local Item = Values("text")
if Item ~= "text" then Log("other") end
if Item ~= nil and Item ~= false then Log(Item) end
if Item == "text" then Log("same") elseif Item ~= 4 then Log("number") end
return Item
)"},
};

// Decompiling and comparing

std::string DecompileWith(const std::string &Bytecode, bool Simplifies, unsigned Passes)
{
    Options Settings;
    Settings.StrictChecks = false;
    Settings.SimplifyControlFlow = Simplifies;
    Settings.OptimizationPasses = Passes;
    ApplyOption(Settings, "metadata", "false");
    return Decompile(Bytecode, Settings).Source;
}

std::string CheckOutput(const std::string &Bytecode, const BehaviorTrace &Expected, bool Simplifies, unsigned Passes)
{
    const std::string Source = DecompileWith(Bytecode, Simplifies, Passes);
    const BehaviorTrace Actual = TraceBehavior(CompileLuau(Source, 1, 0), MaxOutputSteps);
    Check(Actual.IsSameAs(Expected),
          "Expected:\n" + Expected.Events + "\nbut got:\n" + Actual.Events + "\nDecompiled:\n" + Source);
    return Source;
}

// What is left of the added code

struct AddedCode
{
    std::atomic<unsigned> Visible = 0;
    std::atomic<unsigned> Kept = 0;
};

bool HasAnyAddedNumber(const std::string &Source)
{
    return HasAddedNumber(Source, AddedNumbers::Test) || HasAddedNumber(Source, AddedNumbers::Unreachable) ||
           HasAddedNumber(Source, AddedNumbers::UnusedValue);
}

void TestRearranged(const std::string &Name, const std::string &Script, unsigned Number, AddedCode &Added)
{
    static const std::vector<ScrambleKind> Kinds = MakeScrambleKinds();
    const auto &Kind = Kinds[Number % Kinds.size()];
    const unsigned Round = Number / unsigned(Kinds.size());
    RunTest(Name + " (" + Kind.Name + ", " + std::to_string(Number) + ")",
            [&]()
            {
                const std::string Original = CompileLuau(Script, int(Round % 3), 0);
                const BehaviorTrace Expected = TraceBehavior(Original);
                const std::string Bytecode = ScrambleBytecode(Original, Number, Kind.Settings);
                Check(TraceBehavior(Bytecode, MaxOutputSteps).IsSameAs(Expected),
                      "The rearranged code itself is wrong");
                CheckOutput(Bytecode, Expected, true, 0);
                Added.Kept += HasAnyAddedNumber(CheckOutput(Bytecode, Expected, true, 5));
                Added.Visible += HasAnyAddedNumber(CheckOutput(Bytecode, Expected, false, 5));
            });
}

// The tests

void TestCase(const SourceCase &Case, AddedCode &Added)
{
    for (int Optimization : {0, 1, 2})
        RunTest(Case.Name + " (optimization " + std::to_string(Optimization) + ")",
                [&]()
                {
                    const std::string Bytecode = CompileLuau(Case.Source, Optimization, 0);
                    for (unsigned Passes : {0u, 5u})
                        CheckOutput(Bytecode, TraceBehavior(Bytecode), true, Passes);
                });
    for (unsigned Number = 0; Number < 60; ++Number)
        TestRearranged(Case.Name, Case.Source, Number, Added);
}

// A jump out of two loops to a return needs no variables

void TestReturnFromLoops()
{
    const std::string Script = R"(
local Total = 0
for Index = 1, 4 do
    if Choose(1) then
        Total = Total + Index
        continue
    end
    while Choose(2) do
        Log(Index, Total)
        if Total > 5 then
            return Total
        end
    end
end
return Total
)";
    const std::string Bytecode = ScrambleBytecode(CompileLuau(Script, 0, 0), 1, MakeScrambleKinds()[1].Settings);
    const std::string Source = CheckOutput(Bytecode, TraceBehavior(Bytecode), true, 5);
    Check(!Contains(Source, "LoopCompleted"), "The output has a needless variable:\n" + Source);
}

void TestRandomScripts(unsigned Count, unsigned Size, AddedCode &Added)
{
    Tools::RunInParallel(
        Count, Tools::DefaultThreadCount(),
        [&](std::size_t Index)
        {
            const auto Number = unsigned(Index);
            const unsigned Round = Number / 10;
            const ScriptSettings Settings{
                .Statements = Size / 3 + Round % Size, .UsesFunctions = Round % 3 != 0, .UsesObjects = Round % 2 != 0};
            TestRearranged("random_script_" + std::to_string(Size), MakeRandomScript(Round, Settings), Number, Added);
        });
}
}

void TestRearrangedCode()
{
    AddedCode Added;
    Tools::RunInParallel(std::size(Cases), Tools::DefaultThreadCount(),
                         [&](std::size_t Index) { TestCase(Cases[Index], Added); });
    RunTest("return_from_two_loops", TestReturnFromLoops);
    TestRandomScripts(SmallSamples, 12, Added);
    TestRandomScripts(LargeSamples, 40, Added);
    RunTest("added_code_is_removed",
            [&]() { Check(Added.Kept == 0, std::to_string(Added.Kept) + " outputs still have added code"); });
    RunTest("added_code_stays_visible_without_simplification", [&]()
            { Check(Added.Visible > 500, "Only " + std::to_string(Added.Visible) + " outputs show added code"); });
}
}
