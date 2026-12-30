#include "Astra/Decompiler.hpp"
#include "Cases/SimplifiedCases.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
const std::string Prelude = R"LUAU(
local Printed = {}
local function print(...)
    for Index = 1, select("#", ...) do
        table.insert(Printed, tostring((select(Index, ...))))
    end
end
local warn, workspace = print, game or {}
)LUAU";
const std::string Ending = "\nreturn table.concat(Printed, \";\"), warn ~= nil, workspace ~= nil";

std::string DecompileCase(const std::string &Bytecode, bool Simplifies)
{
    Options Settings;
    ApplyOption(Settings, "metadata", "false");
    ApplyOption(Settings, "simplify-control-flow", Simplifies ? "true" : "false");
    return Decompile(Bytecode, Settings).Source;
}

template <typename Checker> void TestCases(const std::vector<SourceCase> &Cases, const Checker &CheckSources)
{
    for (const auto &Case : Cases)
        for (int Optimization : {0, 1, 2})
            for (int Debug : {0, 2})
                RunTest(Case.Name + " (optimization " + std::to_string(Optimization) + ", debug " +
                            std::to_string(Debug) + ")",
                        [&]()
                        {
                            const std::string Bytecode =
                                CompileLuau("do\n" + Prelude + Case.Source + Ending + "\nend", Optimization, Debug);
                            const std::string Expected = RunBytecode(Bytecode);
                            const std::string On = DecompileCase(Bytecode, true);
                            const std::string Off = DecompileCase(Bytecode, false);
                            Check(RunSource(On) == Expected, "Does something else:\n" + On);
                            Check(RunSource(Off) == Expected, "Does something else without the option:\n" + Off);
                            CheckSources(On, Off);
                        });
}

std::size_t CountStepTests(const std::string &Source)
{
    std::size_t Count = 0;
    for (const char *Test : {" == ", " < ", " <= ", " > ", " >= ", " ~= "})
        for (std::size_t Position = Source.find(Test); Position != std::string::npos;
             Position = Source.find(Test, Position + 1))
            ++Count;
    return Count;
}

// Things that must stay

void TestKept()
{
    const std::string Bytecode = CompileLuau(R"LUAU(
local Object, Other = ...
local Step = 1
while Step ~= 0 do
    if Step == 1 then
        local Unused = Object.Field
        if Object == Other then end
        if Object < Other then end
        Step = 2
    elseif Step == 2 then
        local Sum = Object + Other
        Step = 0
    end
end
)LUAU",
                                             1, 2);
    const std::string Source = DecompileCase(Bytecode, true);
    for (const char *Part : {"Object.Field", "Object == Other", "Object < Other", "Object + Other"})
        Check(Contains(Source, Part), std::string("Lost ") + Part + ":\n" + Source);
    Check(!Contains(Source, "while"), "The loop is still there:\n" + Source);
}

void TestParity()
{
    Options Settings;
    ApplyOption(Settings, "parity", "true");
    Check(!Settings.SimplifyControlFlow, "Parity needs the original control flow");
}
}

void TestSimplifiedCode()
{
    TestCases(FlattenedCases, [](const std::string &On, const std::string &Off)
              { Check(CountStepTests(On) + 2 <= CountStepTests(Off), "Still flattened:\n" + On); });
    TestCases(DeadCodeCases,
              [](const std::string &On, const std::string &Off)
              {
                  Check(On.size() <= Off.size(), "The output grew:\n" + On);
                  Check(!Contains(On, "never") && !Contains(On, "tampered") && !Contains(On, "bit32"),
                        "The dead code is still there:\n" + On);
              });
    TestCases(UnchangedCases, [](const std::string &On, const std::string &Off)
              { Check(On == Off, "Changed code that has to stay:\n" + On + "\nWithout the option:\n" + Off); });
    RunTest("Metamethods stay", TestKept);
    RunTest("Parity turns it off", TestParity);
}
}
