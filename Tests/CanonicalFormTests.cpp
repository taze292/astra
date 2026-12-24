#include "Astra/Decompiler.hpp"
#include "CanonicalForm.hpp"
#include "Cases/TestCase.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <vector>

namespace Astra::Tests
{
using Parity::Canonicalize;
using Parity::FindDifference;

namespace
{
// The comparison

const std::string Original = "local t = {}\n"
                             "for i = 1, 3 do t[i] = i * 2 end\n"
                             "local function f(a) return a .. 'x' end\n"
                             "return f(#t)";
const std::string OtherLines = "local t = {}\n\n\n"
                               "for i = 1, 3 do\n  t[i] = i * 2\nend\n\n"
                               "local function f(a)\n  return a .. 'x'\nend\n\n"
                               "return f(#t)";
const std::string OtherConstant = "local t = {}\n"
                                  "for i = 1, 3 do t[i] = i * 3 end\n"
                                  "local function f(a) return a .. 'x' end\n"
                                  "return f(#t)";
const std::string OtherName = "local u = {}\n"
                              "for i = 1, 3 do u[i] = i * 2 end\n"
                              "local function f(a) return a .. 'x' end\n"
                              "return f(#u)";

void TestComparison(int Optimization, int Debug)
{
    auto Compile = [&](const std::string &Source)
    {
        return CompileLuau(Source, Optimization, Debug);
    };
    const std::string Bytecode = Compile(Original);
    const auto Canonical = Canonicalize(Bytecode);

    Check(Debug == 0 || Compile(OtherLines) != Bytecode, "The test case itself is wrong");
    Check(FindDifference(Canonical, Canonicalize(Compile(OtherLines))).empty(), "Line numbers should not matter");
    Check(Canonical != Canonicalize(Compile(OtherConstant)), "It misses a different constant");
    Check(Debug < 2 || Canonical != Canonicalize(Compile(OtherName)), "It misses a different name");
    Check(Canonicalize(Compile("local n = 0\nlocal function f() n += 1 end\nf()\nreturn n")) !=
              Canonicalize(Compile("local n = 0\nlocal function f() return n + 1 end\nf()\nreturn n")),
          "It misses a different capture");

    std::string Changed = Bytecode;
    const std::size_t Code = Changed.find(Canonical.Functions.back().Code);
    Check(Code != std::string::npos, "The instructions are not in the file");
    Changed[Code + 9] ^= 1;
    const std::string Difference = FindDifference(Canonical, Canonicalize(Changed));
    Check(Contains(Difference, "code word 2"), "It finds the wrong place: " + Difference);
}

// The parity option

struct ParityCase
{
    SourceCase Case;
    std::vector<std::pair<int, int>> Levels;
};

const ParityCase ParityCases[] = {
    {{"swap", "local x, y = 1, 2\nx, y = y, x\nprint(x, y)"}, {{0, 2}, {1, 2}, {2, 2}}},
    {{"two changes in a row", "local x, y = ...\nif x then\n    x = y + 1\n    y = x\nend\nprint(x, y)"},
     {{0, 2}, {1, 2}, {2, 2}}},
    {{"written keys", "local u = {[1] = \"x\", [2] = \"y\"}\nprint(u)"}, {{0, 0}, {1, 0}, {1, 2}, {2, 2}}},
    {{"global function", "function add(a, b) return a + b end\nprint(add(1, 2))"},
     {{0, 0}, {1, 0}, {1, 1}, {2, 0}, {2, 1}}},
};

void TestParity(const std::string &Source, int Optimization, int Debug)
{
    const std::string Bytecode = CompileLuau(Source, Optimization, Debug);
    Options Settings;
    ApplyOption(Settings, "parity", "true");
    const std::string Output = Decompile(Bytecode, Settings).Source;
    Check(!Contains(Output, "--"), "There should be no comments:\n" + Output);
    const std::string Difference =
        FindDifference(Canonicalize(Bytecode), Canonicalize(CompileLuau(Output, Optimization, Debug)));
    Check(Difference.empty(), "The bytecode is different: " + Difference + "\n" + Output);
}
}

void TestCanonicalForm()
{
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 1, 2})
            RunTest("Comparison (optimization " + std::to_string(Optimization) + ", debug " + std::to_string(Debug) +
                        ")",
                    [&]() { TestComparison(Optimization, Debug); });
    for (const auto &[Case, Levels] : ParityCases)
        for (const auto &[Optimization, Debug] : Levels)
            RunTest("Parity: " + Case.Name + " (optimization " + std::to_string(Optimization) + ", debug " +
                        std::to_string(Debug) + ")",
                    [&]() { TestParity(Case.Source, Optimization, Debug); });
}
}
