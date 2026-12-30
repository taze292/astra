#include "Astra/Decompiler.hpp"
#include "Cases/VariableCases.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

#include <set>
#include <string>

namespace Astra::Tests
{
namespace
{
constexpr int ChainLengths[] = {2, 3, 4, 5, 8, 13, 30};

struct ReassignedCase
{
    std::string Name;
    std::string Source;
    std::string Expected;
};

const ReassignedCase ReassignedCases[] = {
    {"a value from every path",
     "local function f(a) local x if a == 1 then x = a * 2 elseif a == 2 then x = a - 5 elseif a == 3 then x = a / 2 "
     "else x = -a end print(x) return x end return f(1), f(2), f(3), f(4)",
     "else -Argument1"},
    {"a value that one path changes",
     "local function f(a) local x = a * 2 print(x) if a > 1 then x = x + 5 print(x) end return x end return f(1), f(2)",
     "Value1 += 5"},
    {"a value that a loop changes",
     "local function f(a) local x = a * 2 for i = 1, a do x = x * i + 1 end print(x) return x end return f(1), f(4)",
     "= Value1 * Index + 1"},
};

Options MakeSettings(bool UseNativeCaptures)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeLineComments = false;
    Settings.IncludeUpvalueComments = false;
    Settings.NativeCaptures = UseNativeCaptures;
    return Settings;
}

std::string DecompileAndCompare(const std::string &Bytecode, const Options &Settings)
{
    const std::string Output = Decompile(Bytecode, Settings).Source;
    Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
    return Output;
}

void TestBehavior(const SourceCase &Case)
{
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 2})
        {
            const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
            for (bool UseNativeCaptures : {false, true})
                DecompileAndCompare(Bytecode, MakeSettings(UseNativeCaptures));
            Options Settings;
            Settings.AllowFallback = true;
            Settings.ForceStateMachine = true;
            DecompileAndCompare(Bytecode, Settings);
        }
}

std::set<std::string> NamesAfter(const std::string &Output, const std::string &Start, const std::string &End)
{
    std::set<std::string> Names;
    for (std::size_t Found = Output.find(Start); Found != std::string::npos; Found = Output.find(Start, Found + 1))
    {
        const std::size_t First = Found + Start.size();
        Names.insert(Output.substr(First, Output.find_first_of(End, First) - First));
    }
    return Names;
}

// Values on paths that never meet

enum class PathShape
{
    Chain,
    Nested,
    EarlyReturn
};

std::string MakePaths(PathShape Shape, int Length, const std::string &Use)
{
    std::string Source = "local kept = {}\nlocal function f(kind)\n";
    for (int Index = 1; Index <= Length; ++Index)
    {
        const std::string Number = std::to_string(Index);
        if (Shape == PathShape::Chain)
            Source += Index == 1 ? "if" : "elseif";
        else
            Source += "if";
        Source += " kind == " + Number + " then local v = kind .. '" + std::to_string(Index * Index * 7919 % 1009) +
                  "' " + Use;
        if (Shape == PathShape::Nested && Index < Length)
            Source += " else ";
        if (Shape == PathShape::EarlyReturn)
            Source += " return v .. v end";
        Source += "\n";
    }
    if (Shape == PathShape::Chain)
        Source += "end\n";
    for (int Index = 0; Shape == PathShape::Nested && Index < Length; ++Index)
        Source += "end ";
    Source += "return kind end\nlocal out = ''\nfor i = 1, " + std::to_string(Length + 1) +
              " do out ..= f(i) .. ' ' end\nfor _, g in kept do out ..= g() .. g() .. ' ' end\nreturn out";
    return Source;
}

void TestSeparatePaths(PathShape Shape, int Length, int Optimization)
{
    const std::string Printed = MakePaths(Shape, Length, "print(v, v)");
    const std::string Output = DecompileAndCompare(CompileLuau(Printed, Optimization, 0), MakeSettings(true));
    Check(NamesAfter(Output, "local Value", " \n").size() == std::size_t(Length),
          "Every path needs its own variable:\n" + Output);

    const std::string Captured =
        MakePaths(Shape, Length, "table.insert(kept, function() v ..= 'x' return v end) print(v)");
    const std::string Bytecode = CompileLuau(Captured, Optimization, 0);
    DecompileAndCompare(Bytecode, MakeSettings(true));
    const std::string Boxed = DecompileAndCompare(Bytecode, MakeSettings(false));
    Check(NamesAfter(Boxed, "local ValueCapture = ", "\n").size() >= std::size_t(Length),
          "Every path needs its own table:\n" + Boxed);
}

// Variables that really change

void TestReassigned(const ReassignedCase &Case, int Optimization)
{
    const std::string Output = DecompileAndCompare(CompileLuau(Case.Source, Optimization, 0), MakeSettings(true));
    Check(Contains(Output, Case.Expected), "Should contain " + Case.Expected + ":\n" + Output);
    Check(!Contains(Output, "Value2"), "One variable was split:\n" + Output);
}

// Limits

void TestManyKeptVariables()
{
    std::string Source = "local kept = {}\nlocal n = 0\n";
    for (int Index = 1; Index <= 260; ++Index)
        Source += "do local a = " + std::to_string(Index) +
                  " table.insert(kept, function() a += 1 return a end) n += a end\n";
    Source += "for _, g in kept do n += g() end return n";
    const std::string Bytecode = CompileLuau(Source, 1, 0);
    for (bool UseNativeCaptures : {false, true})
        DecompileAndCompare(Bytecode, MakeSettings(UseNativeCaptures));
}

void TestRepeatedCalls()
{
    const std::string Source = "local function f(g, a) local h = g(a) assert(h(10, -1) == 1) assert(h(-1, -2) == 2) "
                               "assert(h(-1, -2) == 3) assert(h(-1, -2) == 4) return h end local n = 0 "
                               "f(function() return function() n += 1 return n end end) return n";
    const std::string Output = DecompileAndCompare(CompileLuau(Source, 1, 0), MakeSettings(true));
    Check(!Contains(Output, " = -1\n"), "Arguments were kept for the next call:\n" + Output);
}
}

void TestVariables()
{
    for (const auto &Case : VariableCases())
        RunTest(Case.Name, [&]() { TestBehavior(Case); });
    for (int Optimization : {0, 1, 2})
    {
        for (PathShape Shape : {PathShape::Chain, PathShape::Nested, PathShape::EarlyReturn})
            for (int Length : ChainLengths)
                RunTest("Separate paths " + std::to_string(int(Shape)) + ", length " + std::to_string(Length),
                        [&]() { TestSeparatePaths(Shape, Length, Optimization); });
        for (const auto &Case : ReassignedCases)
            RunTest(Case.Name, [&]() { TestReassigned(Case, Optimization); });
    }
    RunTest("Many variables that functions keep", TestManyKeptVariables);
    RunTest("The same call many times", TestRepeatedCalls);
}
}
