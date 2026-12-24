#include "Astra/Decompiler.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <utility>
#include <vector>

namespace Astra::Tests
{
namespace
{
// Names and captures

const char *const NamingSource = R"(
local HTTPServer = 3
local user_value = 5
local String = "literal UserValue HTTPServer Value1 \031123\030"
local function mixedCaseFunction(userValue, ...)
    local totalValue = userValue + HTTPServer
    local function increment(deltaValue) totalValue += deltaValue return totalValue end
    for loopValue = 1, 4 do increment(loopValue) end
    return increment(user_value), String, select('#', ...), ...
end
local function recurse(n) if n == 0 then return 1 end return n * recurse(n-1) end
local answer, text, count, x, y = mixedCaseFunction(7, 9, nil)
local callbacks = {}
for propertyName = 1, 3 do callbacks[#callbacks+1] = function() return propertyName end end
for propertyName = 4, 6 do callbacks[#callbacks+1] = function() return propertyName end end
return answer, text, count, x, y, recurse(5), string.upper("literal"), callbacks[1](), callbacks[4]()
)";

void TestNamingOptions(int Debug)
{
    const std::string Bytecode = CompileLuau(NamingSource, 1, Debug);
    const std::string Expected = RunBytecode(Bytecode);
    for (auto Casing : {VariableCase::Pascal, VariableCase::Camel, VariableCase::Snake, VariableCase::Preserve})
        for (auto Naming : {VariableNaming::Inferred, VariableNaming::Debug, VariableNaming::Generic})
            for (bool UseTypeNames : {false, true})
                for (bool PreserveFunctionNames : {false, true})
                    for (unsigned Passes : {0u, 1u, 5u})
                        for (bool UseStateMachine : {false, true})
                        {
                            Options Settings;
                            Settings.Casing = Casing;
                            Settings.Naming = Naming;
                            Settings.UseTypeNames = UseTypeNames;
                            Settings.PreserveFunctionNames = PreserveFunctionNames;
                            Settings.OptimizationPasses = Passes;
                            Settings.ForceStateMachine = UseStateMachine;
                            Settings.AllowFallback = UseStateMachine;
                            const std::string Output = Decompile(Bytecode, Settings).Source;
                            Check(RunSource(Output) == Expected, "Does something else:\n" + Output);
                        }
}

const char *const CaptureSources[] = {
    "local n=0; local function inc(x) n+=x end; inc(4); inc(3); return n",
    "local a; do local n=1; a=function() n+=1 return n end end; local n=40; return a(),a(),n",
    "local fs={} for i=1,4 do local n=i; fs[i]=function() n+=1 return n end end return fs[1](),fs[4](),fs[1]()",
    "local n=0; local function outer() return function() n+=1 return n end end; local f=outer(); return f(),f(),n",
    "local n=0; local f=function() n+=1 end; local x=n; f(); return x,n",
    "local t={x=3}; function t:add(n) self.x+=n return self.x end return t:add(4),t.x",
    "local t={x=3}; function t:make() local a={x=5}; function a:add(n) self.x+=n return self.x end return "
    "a:add(self.x) end return "
    "t:make()",
    "local t={x=3}; function t:make() local outer=self; local a={x=5}; function a:add(n) self.x+=n return "
    "self.x+outer.x end "
    "return a:add(2) end return t:make()"};

void TestCaptureOptions(const std::string &Bytecode)
{
    for (bool UseNativeCaptures : {false, true})
        for (bool UseStateMachine : {false, true})
        {
            Options Settings;
            Settings.NativeCaptures = UseNativeCaptures;
            Settings.ForceStateMachine = UseStateMachine;
            Settings.AllowFallback = UseStateMachine;
            const std::string Output = Decompile(Bytecode, Settings).Source;
            Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
        }
}

void TestReadableCaptures()
{
    std::string Output = Decompile(CompileLuau(CaptureSources[0])).Source;
    Check(!Contains(Output, "[1] ="), "A captured variable became a table:\n" + Output);
    Output = Decompile(CompileLuau(CaptureSources[5])).Source;
    Check(Contains(Output, ":add(") && Contains(Output, "self."), "A method is not written as one:\n" + Output);
}

// Setting options by name

void TestOptionNames()
{
    Options Settings;
    ApplyOption(Settings, "upvalue-indexes", "false");
    Check(!Settings.IncludeUpvalueIndexes && !Settings.CompactUpvalues, "upvalue-indexes changes the wrong option");

    ApplyOption(Settings, "CompactArrays", "false");
    ApplyOption(Settings, "UseTabs", "true");
    ApplyOption(Settings, "BlankLinesBetweenGroups", "2");
    ApplyOption(Settings, "SpaceInsideTableBraces", "false");
    ApplyOption(Settings, "Casing", "PascalCase");
    ApplyOption(Settings, "Naming", "Inferred");
    Check(!Settings.CompactArrays && Settings.UseTabs && Settings.BlankLinesBetweenGroups == 2 &&
              !Settings.SpaceInsideTableBraces && Settings.Casing == VariableCase::Pascal &&
              Settings.Naming == VariableNaming::Inferred,
          "An option with a PascalCase name is ignored");

    Check(CanonicalOptionKey("MaxAnalysisWork") == "max-analysis-work" &&
              CanonicalOptionKey("ModulePath") == "module-path",
          "CanonicalOptionKey does not know a name");
}

void TestWrongOptions()
{
    const std::pair<const char *, const char *> Unreadable[] = {
        {"compactArrays", "true"}, {"typo", "true"},  {"indent", "2junk"},   {"indent", "-1"},
        {"indent", "4294967296"},  {"header", "yes"}, {"casing", "invalid"},
    };
    for (const auto &[Name, Value] : Unreadable)
        CheckFails(
            [&]()
            {
                Options Settings;
                ApplyOption(Settings, Name, Value);
            });

    const std::pair<const char *, const char *> OutOfRange[] = {
        {"indent", "0"},           {"optimization-passes", "9"},     {"max-nesting", "129"},
        {"max-output-bytes", "0"}, {"BlankLinesBetweenGroups", "4"}, {"max-analysis-cells", "64000001"},
    };
    for (const auto &[Name, Value] : OutOfRange)
    {
        Options Settings;
        ApplyOption(Settings, Name, Value);
        CheckFails([&]() { ValidateOptions(Settings); });
        CheckFails([&]() { Decompile(CompileLuau("return 1"), Settings); });
    }

    for (const std::string Prefix : {"", "1bad", "bad.name", "bad-name", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})
    {
        Options Settings;
        Settings.LocalPrefix = Prefix;
        CheckFails([&]() { ValidateOptions(Settings); });
    }
}

void TestLimits()
{
    const std::string Bytecode = CompileLuau("local n = 2; local function f() return n end; return f");
    Options Settings;
    Settings.MaxOutputBytes = 12;
    CheckFails([&]() { Decompile(Bytecode, Settings); });
    CheckFails([&]() { Disassemble(Bytecode, Settings); });
    Settings = {};
    Settings.MaxAnalysisCells = 1;
    CheckFails([&]() { Decompile(Bytecode, Settings); });
    Settings = {};
    Settings.MaxAnalysisWork = 1;
    CheckFails([&]() { Decompile(Bytecode, Settings); });

    Check(!Options{}.AllowFallback, "State machines have to be off unless they are asked for");
    Settings = {};
    Settings.ForceStateMachine = true;
    CheckFails([&]() { Decompile(Bytecode, Settings); });
}

// Many files, and damaged files

void TestBatch()
{
    const std::string Bytecode = CompileLuau(NamingSource, 1, 2);
    Options Settings;
    Settings.IncludeHeader = false;
    const Result Expected = Decompile(Bytecode, Settings);
    Check(Expected.Stats.InputBytes == Bytecode.size() && Expected.Stats.InstructionCount > 0 &&
              Expected.Stats.SymbolCount > 0,
          "The statistics are missing");

    std::vector<std::string_view> Inputs(19, Bytecode);
    Inputs[3] = "invalid";
    Inputs[11] = {};
    for (unsigned Workers : {1u, 2u, 4u, 0u, 32u})
    {
        const auto Results = DecompileBatch(Inputs, Settings, Workers);
        Check(Results.size() == Inputs.size(), "There is not one result for each input");
        for (std::size_t Index = 0; Index < Inputs.size(); ++Index)
            if (Index == 3 || Index == 11)
                Check(!Results[Index].Succeeded(), "A damaged input has a result");
            else
                Check(Results[Index].Succeeded() && Results[Index].Output.Source == Expected.Source &&
                          Results[Index].Output.Diagnostics == Expected.Diagnostics,
                      "A batch gives a different result");
    }
    Check(DecompileBatch({}, {}, 4).empty(), "An empty batch has results");
    CheckFails([&]() { DecompileBatch(Inputs, {}, 33); });
}

void TestRandomChanges()
{
    const std::string Bytecode = CompileLuau(NamingSource, 1, 2);
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.MaxAnalysisCells = 100000;
    Settings.MaxOutputBytes = 1024 * 1024;
    Settings.MaxNesting = 16;

    auto Describe = [&](const std::string &Input)
    {
        try
        {
            const Result Output = Decompile(Input, Settings);
            std::string Text = Output.Source;
            for (const auto &Diagnostic : Output.Diagnostics)
                Text += Diagnostic;
            return Text;
        }
        catch (const Error &Failure)
        {
            return std::string(Failure.what());
        }
    };

    std::uint32_t Random = 0x12345678;
    for (unsigned Attempt = 0; Attempt < 512; ++Attempt)
    {
        Random = Random * 1664525u + 1013904223u;
        std::string Changed = Bytecode;
        Changed[Random % Changed.size()] ^= char((Random >> 16) | 1);
        Check(Describe(Changed) == Describe(Changed), "Decompiling twice gives different results");
    }
}
}

void TestOptions()
{
    for (int Debug : {0, 2})
        RunTest("Naming options (debug " + std::to_string(Debug) + ")", [&]() { TestNamingOptions(Debug); });
    for (const char *Source : CaptureSources)
        for (int Optimization : {0, 1, 2})
            for (int Debug : {0, 2})
                RunTest(std::string("Capture options: ") + Source,
                        [&]() { TestCaptureOptions(CompileLuau(Source, Optimization, Debug)); });
    RunTest("Readable captures", TestReadableCaptures);
    RunTest("Option names", TestOptionNames);
    RunTest("Wrong options", TestWrongOptions);
    RunTest("Limits", TestLimits);
    RunTest("Batch", TestBatch);
    RunTest("Random changes", TestRandomChanges);
}
}
