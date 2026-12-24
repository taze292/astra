#include "Astra/Decompiler.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
const char *const ProbeSource = "local Shared = select(1, 7)\n"
                                "local function Probe(Input)\n"
                                "    Input.Value = Input.Name\n"
                                "    return Shared, math.abs(Input.Count), \"Marker\\n\\\"\\\\\\000\", 12345.75\n"
                                "end\n"
                                "return Probe";

std::string FindLocator(const std::string &Output)
{
    const std::size_t Start = Output.find("filtergc(");
    Check(Start != std::string::npos, "There is no locator:\n" + Output);
    return Output.substr(Start, Output.find('\n', Start) - Start);
}

void TestNamedFunction()
{
    const std::string Bytecode = CompileLuau(ProbeSource, 1, 2);
    const std::string Output = Decompile(Bytecode).Source;
    Check(Contains(Output, "-- Line: 2 | filtergc(\"function\", { Line = 2, Name = \"Probe\" }, true)"),
          "The locator is wrong:\n" + Output);
    Check(Contains(Output, "[1] Shared (copy)"), "The upvalue comment is wrong:\n" + Output);

    const std::string Query = "local function filtergc(Kind, Options, One) "
                              "assert(Kind=='function' and One==true) "
                              "return Options.Name,Options.Line,Options.Constants end return ";
    Check(RunSource(Query + FindLocator(Output)) == RunSource("return 'Probe',2,nil"),
          "A function with a name needs only its name and line");
}

void TestUnnamedFunction()
{
    const std::string Output = Decompile(CompileLuau(ProbeSource, 1, 0)).Source;
    Check(Contains(Output, "-- Line: 2 | filtergc(\"function\", { Line = 2,"), "The line is missing:\n" + Output);
    Check(!Contains(Output, ", Name = "), "The locator has a name that is not in the bytecode:\n" + Output);
    const std::string Query = "local function filtergc(_, Options) "
                              "return Options.Line,Options.Name,#Options.Constants end return ";
    Check(RunSource(Query + FindLocator(Output)) == RunSource("return 2,nil,5"), "Expected five constants");
}

void TestSwitches()
{
    const std::string Bytecode = CompileLuau(ProbeSource, 1, 2);
    Options Settings;
    Settings.IncludeFunctionLocators = false;
    std::string Output = Decompile(Bytecode, Settings).Source;
    Check(!Contains(Output, "filtergc(") && Contains(Output, "-- Line: 2"),
          "Without locators, the line should still be there:\n" + Output);

    Settings.IncludeFunctionLocators = true;
    Settings.IncludeLineComments = false;
    Check(!Contains(Decompile(Bytecode, Settings).Source, "filtergc("), "IncludeLineComments keeps the locator");

    Settings = {};
    Settings.ModulePath = "game.Module";
    for (bool UseGc : {false, true})
        for (bool UseRequire : {false, true})
            for (bool UseLines : {false, true})
            {
                Settings.IncludeGcLocators = UseGc;
                Settings.IncludeRequireLocators = UseRequire;
                Settings.IncludeLineComments = UseLines;
                Output = Decompile(Bytecode, Settings).Source;
                Check(Contains(Output, " | require(") == (UseLines && UseRequire), "Wrong require locator:\n" + Output);
                Check(Contains(Output, " | filtergc(") == (UseLines && UseGc && !UseRequire),
                      "Wrong filtergc locator:\n" + Output);
                Check(!Contains(Output, " | \n"), "There is a separator without a locator:\n" + Output);
            }
}

// Modules

struct ModuleCase
{
    std::string Name;
    std::string Source;
    std::string Access;
};

const ModuleCase ModuleCases[] = {
    {"direct", "local M={}; function M.Read() return 17 end return M", ".Read"},
    {"nested", "local M={Inner={}}; function M.Inner.Read() return 17 end return M", ".Inner.Read"},
    {"number", "local M={function() return 17 end}; return M", "[1]"},
    {"quoted key", "local M={}; M['#1']=function() return 17 end return M", "[\"#1\"]"},
    {"constructor",
     "local M={}; M.__index=M; function M.new() return setmetatable({},M) end function M.Read() return 17 end "
     "return M.new()",
     ".Read"},
    {"returned function", "return function() return 17 end", ""},
    {"cycle", "local M={}; M.Self=M; function M.Read() return 17 end return M", ".Read"},
    {"not returned", "local M={}; function M.Read() return 17 end return {}", "none"},
    {"one of two",
     "local A,B={},{}; function A.Read() return 17 end function B.Read() return 18 end "
     "if getfenv().Flag then return A else return B end",
     "none"},
    {"conditional", "local M={}; if getfenv().Flag then function M.Read() return 17 end end return M", "none"},
    {"overwritten", "local M={}; function M.Read() return 17 end M.Read=false return M", "none"},
    {"passed on", "local M={}; function M.Read() return 17 end UnknownMutator(M) return M", "none"},
};

void TestModule(const ModuleCase &Case, int Optimization)
{
    Options Settings;
    Settings.ModulePath = "game.ReplicatedStorage.Test";
    Settings.FilterLineField = "StartLine";
    const std::string Output = Decompile(CompileLuau(Case.Source, Optimization, 2), Settings).Source;
    CompileLuau(Output);
    Check(!Contains(Output, "filtergc(\"function\", { Line ="), "FilterLineField is ignored:\n" + Output);
    if (Case.Access == "none")
    {
        Check(!Contains(Output, " | require("), "There should be no require locator:\n" + Output);
        return;
    }

    const std::string Locator = "require(game.ReplicatedStorage.Test)" + Case.Access;
    Check(Contains(Output, " | " + Locator), "Should contain " + Locator + ":\n" + Output);
    const std::string Query =
        "local Module = (function() " + Case.Source +
        " end)()\n"
        "local game = {ReplicatedStorage={Test={}}}\n"
        "local function require(Path) assert(Path==game.ReplicatedStorage.Test) return Module end\n"
        "local Target = " +
        Locator + "\nreturn type(Target),Target()";
    Check(RunSource(Query) == RunSource("return 'function',17"), "The locator finds something else: " + Locator);
}
}

void TestLocators()
{
    RunTest("Locator of a function with a name", TestNamedFunction);
    RunTest("Locator of a function without a name", TestUnnamedFunction);
    RunTest("Locator switches", TestSwitches);
    for (const auto &Case : ModuleCases)
        for (int Optimization : {0, 1, 2})
            RunTest("Module: " + Case.Name + " (optimization " + std::to_string(Optimization) + ")",
                    [&]() { TestModule(Case, Optimization); });
}
}
