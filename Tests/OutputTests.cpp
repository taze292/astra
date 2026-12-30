#include "Astra/Decompiler.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
Options WithoutComments()
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeLineComments = false;
    Settings.IncludeUpvalueComments = false;
    return Settings;
}

void CheckSameBehavior(const std::string &Output, const std::string &Bytecode)
{
    Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
}

// Readable constructs

struct ReadableCase
{
    std::string Name;
    std::string Source;
    std::string Expected;
    std::string Forbidden;
};

const ReadableCase ReadableCases[] = {
    {"a loop over a table has no extra nil",
     "local function f(t) local n = 0 for _, v in t do n += v end return n end return f({1, 2, 3})", " in T do",
     ", nil"},
    {"a loop keeps its names",
     "local s = '' for offset, content in pairs({'a'}) do s ..= offset .. content end return s",
     "for Offset, Content in pairs(", "= Key"},
    {"a nil that cuts off extra results stays",
     "local function g() return function(s, c) c = (c or 0) + 1 if c <= 2 then return c, s or 1 end return nil end, 99 "
     "end local n = 0 for c, k in g(), nil do n += c * k end return n",
     "", ""},
    {"a call inside a call to a builtin function",
     "local bor, lshift = bit32.bor, bit32.lshift local function f(a, b) return bor(a, lshift(b, 4)) end return f(1, "
     "2)",
     "Bor(A, Lshift(B, 4))", "table.pack"},
    {"text with values in it", "local function f(a, b) return `{a}: {b}% \\{done}` end return f('x', 2)",
     "`{A}: {B}% \\{done}`", "string.format"},
    {"adding to a field", "local t = { n = 1 } t.n = t.n + 2 return t.n", ".n += 2", ""},
    {"letters outside of English", "return 'Gr\u00fc\u00dfe', 'x'", "\"Gr\u00fc\u00dfe\"", "\\195"},
    {"pi", "local function f(x) return x * math.pi end return f(2)", "math.pi", "3.14"},
    {"a loop that looks for something",
     "local function f(list) for _, v in list do if v ~= 3 then continue end return v end return nil end "
     "return f({ 1, 3 }), f({ 1 })",
     "if V == 3 then", "continue"},
    {"a loop with an else",
     "local n = 0 for i = 1, 4 do if i == 1 then n = n + 1 print(n) elseif i == 2 then n = n + 2 print(n) else "
     "n = n * 2 end end return n",
     "else\n", "continue"},
    {"a function that is passed to a stored call",
     "local t = { a = {} } local function f(t, k) t.a[k] = select(1, function() return 1 end) end f(t, 'x') "
     "return t.a.x()",
     ".a[K] = select(1, function()", ""},
    {"an if-expression without not",
     "local function f(a, b, c) local x = if not a then b else c return x, x end return f(1, 2, 3), f(nil, 2, 3)",
     "if A then C else B", "if not"},
    {"a comparison after and",
     "local function f(a) local x = a and a.t == 'E' return x, x end return f({ t = 'E' }), f({}), f(nil)",
     "A and A.t == \"E\"", "and true"},
    {"a comparison after or",
     "local function f(a, b) local x = a or b == 2 return x, x end return f(1, 2), f(nil, 2), f(nil, 3)", "A or B == 2",
     "or false"},
    {"a check with several reasons to stop",
     "local function f(a, b, c) if not a or b == 0 or not c then return 1 end return 2 end "
     "return f(1, 1, 1), f(1, 0, 1), f(nil, 1, 1)",
     "if not A or B == 0 or not C then", "if not ("},
    {"a check with one not",
     "local function f(a, b, c) if a and not b and not c then return 1 end return 2 end "
     "return f(1), f(1, 1), f(nil), f(1, nil, 1)",
     "A and not B and not C", "not (not"},
    {"a call that starts with a bracket", "tostring(1); ('a'):rep(2) return 1", ";(\"a\"):rep(2)", "do\n"},
};

void TestReadable(const ReadableCase &Case, int Optimization)
{
    const std::string Bytecode = CompileLuau(Case.Source, Optimization, 2);
    const std::string Output = Decompile(Bytecode, WithoutComments()).Source;
    CheckSameBehavior(Output, Bytecode);
    Check(Contains(Output, Case.Expected), "Should contain " + Case.Expected + ":\n" + Output);
    Check(Case.Forbidden.empty() || !Contains(Output, Case.Forbidden),
          "Should not contain " + Case.Forbidden + ":\n" + Output);
}

// Variables without debug information

const ReadableCase VariableCases[] = {
    {"a counter that a loop and its functions change",
     "local function f(list) print(#list) local alive = 0 local out = {} for _, v in list do out[v] = function() alive "
     "-= 1 return alive end alive += 1 end return out[1](), alive end return f({ 1, 2 })",
     "Value1 += 1", "[1] ="},
    {"a changed parameter",
     "local function f(text, n) text = tostring(text) if n > 1 then text = text:rep(n) end return text end return f(5, "
     "2), f(6, 1)",
     "Argument1 = tostring(Argument1)", "local Value"},
    {"a changed loop variable",
     "local out = {} for key, value in { a = 1 } do if value == 1 then key = key .. \"x\" end out[key] = value end "
     "return out.ax",
     "Key ..= \"x\"", "= Key\n"},
    {"a value that is changed step by step",
     "local function f(a, b) local x = a * b print(x) x = x + a print(x) x = x * 2 return x end return f(2, 3)",
     "Value1 += Argument1", "Value2"},
    {"two values that share a register",
     "local function f(a) do local x = a * 2 print(x, x) end do local y = a .. \"!\" print(y, y) end end f(2) return 1",
     "local Value2 = ", "\n    Value1 = "},
    {"two values on different paths",
     "local function f(a) if a > 1 then local x = a * 2 print(x, x) else local y = a - 5 print(y, y) end return a end "
     "return f(1), f(2)",
     "local Value2 = ", "local Value1\n"},
    {"one value from different paths",
     "local function f(a) local x if a > 1 then x = a * 2 else x = a - 5 end print(x) return x end return f(1), f(2)",
     "", "Value2"},
};

void TestVariables(const ReadableCase &Case, int Optimization)
{
    const std::string Bytecode = CompileLuau(Case.Source, Optimization, 0);
    const std::string Output = Decompile(Bytecode, WithoutComments()).Source;
    CheckSameBehavior(Output, Bytecode);
    Check(Contains(Output, Case.Expected), "Should contain " + Case.Expected + ":\n" + Output);
    Check(!Contains(Output, Case.Forbidden), "Should not contain " + Case.Forbidden + ":\n" + Output);
}

// Names

struct NameCase
{
    std::string Source;
    std::string Expected;
};

const NameCase TypeNameCases[] = {
    {"local A,B={},{}; print(A,B); return A,B", "local Table1 = {}"},
    {"local A=123; print(A); return A", "local Number1 = 123"},
    {"local A='hello'; print(A); return A", "local String1 = \"hello\""},
    {"local A=true; print(A); return A", "local Boolean1 = true"},
    {"local A=function() return 1 end; print(A); return A", "local function Function1("},
    {"local A={}; if ... then A=123 end print(A); return A, 1", "local Value1"},
    {"local A={}; print(Table1,A); return A, 1", "local Table2 = {}"},
    {"local A={}; print(A); return A", "local Module = {}"},
    {"local A={} A.__index=A print(A) return A, 1", "local Class = {}"},
    {"local A=... local B=A.IS_CLIENT print(B) return B, 1", "local IsClient = "},
    {"local A=... local B=A:GetMousePosition() print(B) return B, 1", "local MousePosition = "},
    {"local A=... for _, B in pairs(A.Items) do print(B) end", "for _, Item in pairs("},
};

void TestTypeName(const NameCase &Case)
{
    const std::string Output = Decompile(CompileLuau(Case.Source, 0, 0)).Source;
    Check(Contains(Output, Case.Expected), "Should contain " + Case.Expected + ":\n" + Output);
    CompileLuau(Output);
}

void TestCasing()
{
    const std::string Bytecode = CompileLuau("local user_value = select(1, 9)\n"
                                             "local function mixedCaseFunction() return user_value end\n"
                                             "return mixedCaseFunction",
                                             1, 2);
    Options Settings;
    Settings.Casing = VariableCase::Preserve;
    Check(Contains(Decompile(Bytecode, Settings).Source, "user_value"), "A preserved name changed");
    Settings.Casing = VariableCase::Snake;
    Settings.PreserveFunctionNames = false;
    Check(Contains(Decompile(Bytecode, Settings).Source, "mixed_case_function"), "A function name is not snake_case");

    const std::string Function = CompileLuau("local function lowerCamel() return 7 end return lowerCamel", 1, 2);
    Check(Contains(Decompile(Function).Source, "function lowerCamel("), "The spelling of a function name changed");

    Settings = {};
    Settings.ArgumentPrefix = "arg";
    Settings.LocalPrefix = "temp";
    Settings.UseTypeNames = false;
    Settings.Casing = VariableCase::Camel;
    Check(Contains(Decompile(CompileLuau("return function(input) return input+1 end"), Settings).Source, "arg1"),
          "ArgumentPrefix is ignored");
}

// Spacing, comments, and copies

void TestSpacing()
{
    const std::string Output = Decompile(CompileLuau("local Shared = select(1, 7)\n"
                                                     "local function Probe(Input)\n"
                                                     "    local First = Input.Name\n"
                                                     "    local Second = Input.Value\n"
                                                     "    Input.Value = First\n"
                                                     "    Input.Name = Second\n"
                                                     "    return Shared\n"
                                                     "end\n"
                                                     "return Probe",
                                                     1, 2))
                                   .Source;
    Check(Contains(Output, "local First = Input.Name\n    local Second = Input.Value\n\n    Input.Value = First"),
          "Locals are not a group of their own:\n" + Output);
    Check(Contains(Output, "\n\n    return "), "There is no blank line before return:\n" + Output);
    Check(!Contains(Output, "\n    \n"), "A blank line has spaces in it:\n" + Output);
}

void TestParagraphs()
{
    const std::string Output = Decompile(CompileLuau("local function Build(Parent)\n"
                                                     "    local Frame = Instance.new('Frame')\n"
                                                     "    Frame.Name = 'Box'\n"
                                                     "    Frame.Parent = Parent\n"
                                                     "    local Count = Parent.Count\n"
                                                     "    if Count then\n"
                                                     "        print(Count)\n"
                                                     "    end\n"
                                                     "    for Index = 1, 3 do print(Index) end\n"
                                                     "end\n"
                                                     "return Build",
                                                     1, 2),
                                         WithoutComments())
                                   .Source;
    Check(Contains(Output, "Instance.new(\"Frame\")\n    Frame.Name = \"Box\"\n    Frame.Parent = Parent\n\n"),
          "The new object and its fields are not together:\n" + Output);
    Check(Contains(Output, "local Count = Parent.Count\n    if Count then"),
          "A value is not next to the check that uses it:\n" + Output);
    Check(Contains(Output, "end\n\n    for Index = 1, 3 do"), "Two blocks are not separated:\n" + Output);
}

void TestBlankLinesAndTabs()
{
    const std::string Bytecode = CompileLuau("local function f(x) if x then return function(y) if y then return "
                                             "'    {keep}' end return 'other' end end return f end "
                                             "return type(f(true))");
    Options Settings = WithoutComments();
    Settings.UseTabs = true;
    const std::string Tabs = Decompile(Bytecode, Settings).Source;
    Check(Contains(Tabs, "\n\t\t") && !Contains(Tabs, "\n "), "UseTabs still uses spaces:\n" + Tabs);
    Check(Contains(Tabs, "    {keep}"), "Spaces inside a string changed:\n" + Tabs);

    for (unsigned Count : {0u, 1u, 2u})
    {
        Settings.BlankLinesBetweenGroups = Count;
        const std::string Output = Decompile(Bytecode, Settings).Source;
        CheckSameBehavior(Output, Bytecode);
        Check(Contains(Output, "\n\n") == (Count > 0), "Wrong number of blank lines:\n" + Output);
        Check(!Contains(Output, std::string(Count + 3, '\n')), "Too many blank lines:\n" + Output);
        Check(Count == 0 || Contains(Output, std::string(Count + 1, '\n')), "Too few blank lines:\n" + Output);
    }
}

void TestHeader()
{
    const std::string Output = Decompile(CompileLuau("return 1")).Source;
    Check(Output.starts_with("-- Decompiled with Astra | Bytecode Version: ") && Contains(Output, "\n-- Time taken: "),
          "The header is different:\n" + Output);
}

void TestCopies()
{
    std::string Output = Decompile(CompileLuau("local A,B={},{} A[1]=0 B[1]=1 return A,B", 1, 0)).Source;
    Check(Contains(Output, "return { 0 }, { 1 }"), "Two small tables were not written in place:\n" + Output);

    Output = Decompile(CompileLuau("local A={}; local B=A; print(B,B); return B", 1, 0)).Source;
    Check(Contains(Output, "print(Module, Module)") && !Contains(Output, "local Module2"),
          "A second name for the same table is still there:\n" + Output);

    Output = Decompile(CompileLuau("local A=1; local B=A; A=2; return B,A", 1, 0)).Source;
    Check(Contains(Output, "return 1, 2") || Contains(Output, "return Number1, 2"),
          "A copy of a variable that changes later is wrong:\n" + Output);
}

// Upvalue comments

const char *const NestedCaptures = R"(
local Copy = tonumber("3")
local Ref = 0
local function Bump()
    local function Add()
        Ref += Copy
        return Ref
    end
    return Add()
end
Bump()
return Bump()
)";

void TestUpvalueComments(const std::string &Bytecode, bool UseTabs, bool UseIndexes, bool UseCompact)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeLineComments = false;
    Settings.IncludeUpvalueIndexes = UseIndexes;
    Settings.CompactUpvalues = UseCompact;
    Settings.UseTabs = UseTabs;
    Settings.IndentWidth = 2;
    const std::string Output = Decompile(Bytecode, Settings).Source;
    CheckSameBehavior(Output, Bytecode);

    Check(Contains(Output, "-- Upvalues:") == UseCompact, "CompactUpvalues is ignored:\n" + Output);
    Check(Contains(Output, "[1] ") == UseIndexes && Contains(Output, "[2] ") == UseIndexes,
          "IncludeUpvalueIndexes is ignored:\n" + Output);
    Check(Contains(Output, " (copy)") && Contains(Output, " (ref)") && !Contains(Output, "(type "),
          "It does not say how the variables are captured:\n" + Output);
    if (!UseCompact)
    {
        const std::string Indent = UseTabs ? "\t" : "  ";
        Check(Contains(Output, Indent + "--[[\n" + Indent + Indent + "Upvalues\n") &&
                  Contains(Output, "\n" + Indent + "]]--\n"),
              "The comment is not an indented block:\n" + Output);
        Check(!Contains(Output, "-- [1] "), "The block still has line comments in it:\n" + Output);
        Check(Contains(Output, Indent + Indent + "--[[\n" + Indent + Indent + Indent + "Upvalues\n"),
              "The comment of the inner function has the wrong indentation:\n" + Output);
    }

    Settings.IncludeUpvalueComments = false;
    const std::string Without = Decompile(Bytecode, Settings).Source;
    CheckSameBehavior(Without, Bytecode);
    Check(!Contains(Without, "Upvalues"), "IncludeUpvalueComments is ignored:\n" + Without);
}

// Luau's limit of 200 local variables

std::string DeeplyNestedSource()
{
    const unsigned Count = 12;
    const unsigned Depth = 40;
    auto Name = [](unsigned Index)
    {
        return "v" + std::to_string(Index % Count + 1);
    };

    std::string Names, Rotated, Initial, Sum;
    for (unsigned Index = 0; Index < Count; ++Index)
    {
        const std::string Separator = Index ? ", " : "";
        Names += Separator + Name(Index);
        Rotated += Separator + Name(Index + 1);
        Initial += Separator + "seed + " + std::to_string(Index + 1);
        Sum += (Index ? " + " : "") + Name(Index);
    }

    std::string Source = "local function step(x) return x % 7 ~= 3 end\nlocal out = {}\n"
                         "local function run(seed)\nlocal " +
                         Names + " = " + Initial + "\n";
    for (unsigned Level = 0; Level < Depth; ++Level)
        Source += Names + " = " + Rotated + "\nif step(" + Name(0) + ") then " + Name(2) + " = " + Name(2) + " + " +
                  std::to_string(Level) + " end\nif step(" + Name(1) + " + " + std::to_string(Level) + ") then\n";
    Source += "out[#out + 1] = " + Sum + "\n";
    for (unsigned Level = 0; Level < Depth; ++Level)
        Source += "end\n";
    return Source + "end\nfor seed = 1, 60 do run(seed) end\nlocal total = 0\n"
                    "for i, x in out do total = (total * 31 + x + i) % 1000000007 end\nreturn total, #out";
}

void TestLocalLimit(int Optimization)
{
    const std::string Bytecode = CompileLuau(DeeplyNestedSource(), Optimization);
    CheckSameBehavior(Decompile(Bytecode).Source, Bytecode);
}

void TestSharedBranchStart(const std::string &Source)
{
    const std::string Bytecode = CompileLuau(Source);
    CheckSameBehavior(Decompile(Bytecode).Source, Bytecode);
}
}

void TestOutput()
{
    for (const auto &Case : ReadableCases)
        for (int Optimization : {1, 2})
            RunTest("Readable: " + Case.Name, [&]() { TestReadable(Case, Optimization); });
    for (const auto &Case : VariableCases)
        for (int Optimization : {0, 1})
            RunTest("Variables: " + Case.Name, [&]() { TestVariables(Case, Optimization); });
    for (const auto &Case : TypeNameCases)
        RunTest("Name in " + Case.Source, [&]() { TestTypeName(Case); });
    RunTest("Casing", TestCasing);
    RunTest("Spacing", TestSpacing);
    RunTest("Paragraphs", TestParagraphs);
    RunTest("Blank lines and tabs", TestBlankLinesAndTabs);
    RunTest("Header", TestHeader);
    RunTest("Copies", TestCopies);

    for (int Debug : {0, 2})
        for (bool UseTabs : {false, true})
            for (bool UseIndexes : {false, true})
                for (bool UseCompact : {false, true})
                    RunTest("Upvalue comments",
                            [&]()
                            {
                                TestUpvalueComments(CompileLuau(NestedCaptures, 0, Debug), UseTabs, UseIndexes,
                                                    UseCompact);
                            });

    for (int Optimization : {1, 2})
        RunTest("Local variable limit", [&]() { TestLocalLimit(Optimization); });
    RunTest("Branches that start the same",
            []()
            {
                TestSharedBranchStart("local b, c = select(2, 1, 2, 3); local a, d; if select('#', b) > 1 then a = b; "
                                      "d = c; c = 1 else a = b; d = c; c = 2 end; return a, c, d");
                TestSharedBranchStart("local n = select(1, 1); local function bump() n += 1; return n > 5 end; local "
                                      "a; if bump() then a = n; n = 0 else a = n; n = 3 end; return a, n");
            });
}
}
