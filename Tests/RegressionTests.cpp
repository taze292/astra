#include "Astra/Decompiler.hpp"
#include "ExpressionParser.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
struct Regression
{
    std::string Name;
    std::string Source;
    std::string Expected;
};

const Regression Regressions[] = {
    {"a negative number to the power of something",
     "local function f(x) local base = -2 return base ^ x end return f(2), f(3), (-1) ^ f(2)", "(-1) ^ "},
    {"negative infinity to the power of something", "local function f(x) return (-math.huge) ^ x end return f(2)", ""},
    {"not in front of an if-expression",
     "local function f(a, b, c, d) if not (if a == b then c else d) then return 'no' end return 'yes' end "
     "return f(1, 1, true, false), f(1, 2, true, false), f(1, 1, false, true), f(1, 2, false, true)",
     "if not (if "},
    {"require without an argument", "local ok = pcall(function() local module = require() return module end) return ok",
     "require()"},
    {"list items that are read before a call keep their order",
     "local log = '' local source = setmetatable({}, { __index = function(_, key) log ..= key return key end }) "
     "local function call(value) log ..= value return value end local function join(list) return table.concat(list) "
     "end "
     "return join({ source.a, call('b'), source.c, call('d') }), log",
     ""},
    {"list items with a call between them keep their order",
     "local function join(list) return type(list[1]) .. tostring(list[2]) .. tostring(list[3]) .. type(list[4]) end "
     "return join({ string.len, string.len('abc'), 'x', { 1, 2 } })",
     "{ 1, 2 }"},
    {"a list of all arguments with another item",
     "local function f(...) local list = { ... } list[5] = 'x' return #list, list[1], list[2], list[3], list[5] end "
     "return f(1, 2, 3)",
     "{ ... }"},
    {"code after an endless loop",
     "local function f(a) if a then while true do if a > 3 then return a end a += 1 end end return 0 end "
     "return f(1), f(nil)",
     ""},
    {"a function in a loop gets its own variables",
     "local list = {} for i = 1, 3 do local n = i list[i] = function() n += 1 return n end end "
     "return list[1](), list[1](), list[2](), list[3]()",
     ""},
    {"calls in a condition run in order",
     "local log = '' local function call(name, result) log ..= name return result end "
     "local function f(a) if (call('a', a) and call('b', false)) or call('c', not a) then return 1 end return 2 end "
     "return f(true), f(false), log",
     ""},
    {"a loop that only ends through the loop around it",
     "local function f(list) local n = 0 for _, limit in list do while true do n += 1 if n > limit then break end "
     "if n > 50 then return -n end end if n % 2 == 0 then continue end n += 10 end return n end "
     "return f({ 3, 9, 20 }), f({ 80 })",
     ""},
    {"a loop value that changes first",
     "local function f(list) local sum = 0 for _, value in list do value = value + 1 sum = sum * 10 + value end "
     "return sum end return f({ 1, 2, 3 })",
     ""},
    {"a loop number that changes first",
     "local function f(limit) local sum = 0 for i = 1, limit do i = i + 1 sum = sum * 10 + i end return sum end "
     "return f(3)",
     ""},
    {"a loop key that changes first",
     "local function f(list) local log = '' for key, value in list do key = key .. '!' log ..= key .. value end "
     "return log end return f({ 'a', 'b' })",
     ""},
};

void TestRegression(const Regression &Case, int Optimization, int Debug)
{
    const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
    const std::string Output = Decompile(Bytecode).Source;
    Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
    Check(Contains(Output, Case.Expected), "Should contain " + Case.Expected + ":\n" + Output);
}

void TestLongConditions()
{
    const std::string Function = "function(Alpha, Beta, Gamma) if Alpha.FirstField == Beta.FirstField and "
                                 "Alpha.OtherField == Beta.OtherField and Gamma then print(1) end end";
    std::string Source = "return {";
    for (int Count = 0; Count < 1200; ++Count)
        Source += Function + ",\n";
    const std::string Output = Decompile(CompileLuau(Source + "}", 1, 2)).Source;
    const std::string Condition = "if Alpha.FirstField == Beta.FirstField and Alpha.OtherField == Beta.OtherField and "
                                  "Gamma then";
    std::size_t Count = 0;
    for (std::size_t Start = Output.find(Condition); Start != std::string::npos;
         Start = Output.find(Condition, Start + 1))
        ++Count;
    Check(Count == 1200, "Only " + std::to_string(Count) + " of 1200 equal conditions look the same");
}

void TestFunctionEnd()
{
    const std::string Bodies[] = {
        "return if a then b else c",
        "local x = if a then if b then 1 else 2 else 3 if x then return x end",
        "local t = { if a then 1 else 2, (if b then 3 else 4) } for i in t do if i then break end end",
        "repeat local x = not if a then b else c until if x then a else b",
        "if a then return if b then 1 elseif c then 2 else 3 else return 4 end",
        "while if a then b else c do f() end",
        "f(function() return -if a then 1 else 2 end)",
        "return 'if ' .. if a then 'end' else \"then\"",
    };
    for (const auto &Body : Bodies)
    {
        const std::string Source = "f(function(a, b, c) " + Body + " end, 1)";
        ExpressionParser Parser(Source);
        const int Call = Parser.ParseExpression();
        Check(Parser.IsComplete(), "Could not parse " + Source);
        Check(Parser.Nodes[std::size_t(Call)].Children.size() == 3, "Wrong number of arguments in " + Source);
    }
}

void TestGlobalSelf()
{
    Options Settings;
    Settings.MethodSyntax = true;
    Settings.PreserveRegisters = true;
    const std::string Bytecode = CompileLuau("function f(self, a) return self + a end return f(1, 2)", 1, 2);
    const std::string Output = Decompile(Bytecode, Settings).Source;
    Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
}

void TestManyConstants()
{
    std::string Source = "local list = {}\n";
    for (int Index = 0; Index < 33000; ++Index)
        Source += "list['a" + std::to_string(Index) + "']=1 ";
    Source += "\nlocal value = game:GetService('RunService') print(value, value)";
    const std::string Output = Decompile(CompileLuau(Source, 1, 0)).Source;
    Check(Contains(Output, "local RunService = game:GetService(\"RunService\")"), "The service has no name");
}
}

void TestRegressions()
{
    for (const auto &Case : Regressions)
        for (int Optimization : {0, 1, 2})
            for (int Debug : {0, 2})
                RunTest(Case.Name, [&]() { TestRegression(Case, Optimization, Debug); });
    RunTest("long conditions", TestLongConditions);
    RunTest("the end of a function", TestFunctionEnd);
    RunTest("a global function with self", TestGlobalSelf);
    RunTest("a service after many constants", TestManyConstants);
}
}
