#include "TestGroups.hpp"

#include <iostream>
#include <string>

using namespace Astra::Tests;

namespace
{
struct Group
{
    std::string Name;
    void (*Run)();
};

const Group Groups[] = {
    {"Language", TestLanguage},
    {"Classes", TestClasses},
    {"ControlFlow", TestControlFlow},
    {"EndlessLoops", TestEndlessLoops},
    {"Output", TestOutput},
    {"Names", TestNames},
    {"Locators", TestLocators},
    {"Tables", TestTables},
    {"Options", TestOptions},
    {"InlineFunctions", TestInlineFunctions},
    {"Optimizations", TestOptimizations},
    {"BytecodeChecks", TestBytecodeChecks},
    {"DamagedBytecode", TestDamagedBytecode},
    {"CanonicalForm", TestCanonicalForm},
    {"BridgeScript", TestBridgeScript},
    {"Regressions", TestRegressions},
    {"ScrambledCode", TestScrambledCode},
    {"RandomGraphs", TestRandomGraphs},
    {"RearrangedCode", TestRearrangedCode},
    {"SimplifiedCode", TestSimplifiedCode},
    {"Variables", TestVariables},
};
}

int main(int ArgumentCount, char **ArgumentValues)
{
    const std::string Chosen = ArgumentCount > 1 ? ArgumentValues[1] : "";
    if (ArgumentCount > 2)
        SetCaseFilter(ArgumentValues[2]);

    bool HasRun = false;
    for (const auto &Current : Groups)
    {
        if (!Chosen.empty() && Chosen != Current.Name)
            continue;
        std::cout << Current.Name << std::endl;
        Current.Run();
        HasRun = true;
    }
    if (!HasRun)
    {
        std::cerr << "There is no test group called " << Chosen << '\n';
        return 1;
    }
    return FinishTests();
}
