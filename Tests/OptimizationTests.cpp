#include "Astra/Decompiler.hpp"
#include "Cases/OptimizationCases.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
void TestCase(const OptimizationCase &Case, int Debug)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeUpvalueComments = false;
    Settings.IncludeLineComments = false;
    const std::string Bytecode = CompileLuau(Case.Source, 2, Debug);
    const std::string Output = Decompile(Bytecode, Settings).Source;
    const std::string Wanted = RunBytecode(Bytecode);
    const std::string Actual = RunSource(Output);
    Check(Actual == Wanted, "Expected " + Wanted + "\nbut got  " + Actual + "\n" + Output);
    if (Debug != 1)
        return;
    for (const auto &Text : Case.Expected)
        Check(Contains(Output, Text), "Should contain " + Text + ":\n" + Output);
    for (const auto &Text : Case.Forbidden)
        Check(!Contains(Output, Text), "Should not contain " + Text + ":\n" + Output);
}

void TestCases(const std::vector<OptimizationCase> &Cases)
{
    for (const auto &Case : Cases)
        for (int Debug : {0, 1, 2})
            RunTest(Case.Name + " (debug " + std::to_string(Debug) + ")", [&]() { TestCase(Case, Debug); });
}

void TestSwitch()
{
    Options Settings;
    Settings.UndoOptimizations = false;
    const std::string Bytecode = CompileLuau(UnrolledLoopCases.front().Source, 2);
    Check(!Contains(Decompile(Bytecode, Settings).Source, "for "), "The loop came back without being asked for");
}

void TestLocatorsStay()
{
    const std::string Bytecode = CompileLuau(R"(
local list = {}
local function add(text, size)
    list[#list + 1] = text
    list[text] = size
end
return function()
    add("Sword", 70000.5)
    for i = 1, 4 do
        list[i * 3] = i
    end
end
)",
                                             2);
    auto LocatorsOf = [&](bool UndoOptimizations)
    {
        Options Settings;
        Settings.UndoOptimizations = UndoOptimizations;
        const std::string Output = Decompile(Bytecode, Settings).Source;
        Check(Contains(Output, "add(\"Sword\", 70000.5)") == UndoOptimizations, "The call is wrong:\n" + Output);
        const auto Start = Output.find("return function()");
        return Output.substr(Start, Output.find("]]--", Start) - Start);
    };
    Check(LocatorsOf(true) == LocatorsOf(false), "The running function has other constants or upvalues");
}
}

void TestOptimizations()
{
    TestCases(InlinedCallCases);
    TestCases(UnrolledLoopCases);
    TestCases(LookalikeCases);
    RunTest("keeping optimized code", TestSwitch);
    RunTest("locators of changed functions", TestLocatorsStay);
}
}
