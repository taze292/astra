#include "Astra/Decompiler.hpp"
#include "Cases/ClassCases.hpp"
#include "Cases/LanguageCases.hpp"
#include "LuauFlags.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"
#include "ToolSupport.hpp"

#include <filesystem>

namespace Astra::Tests
{
namespace
{
std::string DecompileWithoutComments(const std::string &Source, int Optimization, int Debug)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeLineComments = false;
    Settings.IncludeUpvalueComments = false;
    return Decompile(CompileLuau(Source, Optimization, Debug), Settings).Source;
}

void TestFile(const std::filesystem::path &Path, const std::string &Start = {})
{
    if (std::filesystem::exists(Path))
        TestAllLevels({Path.filename().string(), Start + Tools::ReadFile(Path)});
}

// Every way to write the output

struct OutputStyle
{
    std::string Name;
    void (*Change)(Options &);
};

const OutputStyle Styles[] = {
    {"snake case", [](Options &Settings) { Settings.Casing = VariableCase::Snake; }},
    {"camel case", [](Options &Settings) { Settings.Casing = VariableCase::Camel; }},
    {"own casing", [](Options &Settings) { Settings.Casing = VariableCase::Preserve; }},
    {"generic names", [](Options &Settings) { Settings.Naming = VariableNaming::Generic; }},
    {"debug names", [](Options &Settings) { Settings.Naming = VariableNaming::Debug; }},
    {"renamed functions", [](Options &Settings) { Settings.PreserveFunctionNames = false; }},
    {"boxed captures", [](Options &Settings) { Settings.NativeCaptures = false; }},
    {"no method syntax", [](Options &Settings) { Settings.MethodSyntax = false; }},
    {"no cleanup", [](Options &Settings) { Settings.OptimizationPasses = 0; }},
    {"kept registers", [](Options &Settings) { Settings.PreserveRegisters = true; }},
    {"tabs", [](Options &Settings) { Settings.UseTabs = true; }},
    {"no spacing", [](Options &Settings) { Settings.GroupSpacing = false; }},
};

void TestStyles(const SourceCase &Case)
{
    for (const auto &Style : Styles)
        for (int Optimization : {0, 1, 2})
            for (int Debug : {0, 2})
                RunTest(Case.Name + " (" + Style.Name + ", optimization " + std::to_string(Optimization) + ", debug " +
                            std::to_string(Debug) + ")",
                        [&]()
                        {
                            Options Settings;
                            Style.Change(Settings);
                            const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
                            const std::string Output = Decompile(Bytecode, Settings).Source;
                            Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
                        });
}

// How a class looks

void TestLayout()
{
    const std::string Source = R"(open class Animal
    public Name
    private _Age

    function __init(self, Name, Age)
        self.Name = Name
        self._Age = Age
    end

    function GetAge(self)
        return self._Age
    end

    private function _Grow(self)
        self._Age += 1
    end
end

local class Dog extends Animal
end

return Dog("Rex", 3):GetAge()
)";
    for (int Optimization : {0, 1, 2})
    {
        const std::string Output = DecompileWithoutComments(Source, Optimization, 2);
        Check(Output == Source, "The class looks different:\n" + Output);
    }
}

void TestExports()
{
    const std::string Output = DecompileWithoutComments("export class Tool\n    public Name\nend\n", 1, 2);
    Check(Contains(Output, "class Tool\n    public Name\nend"), "Lost an exported class:\n" + Output);
    CompileLuau(Output);
}

void TestPrivateNames()
{
    const std::string Source = R"(
class Player
    private _a
    private _b
    private _c
    private _d
    function __init(self, options) self._a = options.Speed self._d = 5 end
    function GetHealth(self) return self._b end
    function SetTeam(self, value) self._c = value end
    private function _go(self) end
end)";
    const std::string Output = DecompileWithoutComments(Source, 1, 0);
    for (const char *Name : {"private _Speed\n", "private _Health\n", "private _Team\n", "private _Field4\n",
                             "private function _Method1("})
        Check(Contains(Output, Name), "A private member should be called " + std::string(Name) + Output);
}
}

void TestClasses()
{
    if (!Tools::ClassFlags::AreAvailable())
        return;
    const Tools::ClassFlags WithClasses;

    for (const auto &Case : ClassCases)
    {
        TestAllLevels(Case);
        TestStyles(Case);
    }
    for (const auto &Case : LanguageCases)
        TestAllLevels(Case);
    TestFile(std::filesystem::path(ASTRA_SOURCE_DIR) / "Examples/Classes.luau");
    TestFile(std::filesystem::path(ASTRA_SOURCE_DIR) / "Examples/Metatables.luau");
    TestFile(std::filesystem::path(ASTRA_LUAU_DIR) / "tests/conformance/classes.luau",
             "local function print() end local function collectgarbage() end ");
    RunTest("Layout", TestLayout);
    RunTest("Exports", TestExports);
    RunTest("Private names", TestPrivateNames);
}
}
