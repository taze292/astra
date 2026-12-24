#include "Astra/Decompiler.hpp"
#include "Cases/TestCase.hpp"
#include "TableLayout.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
// Layout of tables

const SourceCase FormatCases[] = {
    {"ordered strings", R"(local t={[1]="hi",[2]="bye"} return t[1],t[2],t[3])"},
    {"array gap", R"(local t={[1]="hi",[2]="bye",[4]="later"} return t[1],t[2],t[3],t[4])"},
    {"nil terminates prefix", R"(local t={[1]="hi",[2]=nil,[3]="later"} return t[1],t[2],t[3])"},
    {"duplicate index", R"(local t={[1]="old",[2]="two",[1]="new"} return t[1],t[2])"},
    {"dynamic collision", R"(local index=1 local t={[1]="old",[index]="new"} return t[1],t[2])"},
    {"computed collision", R"(local t={[1]="old",[1+0]="new"} return t[1],t[2])"},
    {"existing list field", R"(local t={[1]="old","new"} return t[1],t[2])"},
    {"mixed hash", R"(local t={[1]="one",[2]="two",tag="tag",[4]="four"} return t[1],t[2],t[3],t[4],t.tag)"},
    {"quoted hash", R"(local t={[1]="one",[2]="two",["tag"]="tag"} return t[1],t[2],t.tag)"},
    {"literal nil text", R"(local t={[1]="nil",[2]="-- {[1]=x, [2]=y}"} return t[1],t[2])"},
    {"nested tables", R"(local t={[1]={[1]="nested",[2]="two"},[2]=3} return t[1][1],t[1][2],t[2])"},
    {"final call arity", R"(local function f() return 2,3 end local t={[1]=1,[2]=f()} return t[1],t[2],t[3])"},
    {"final vararg arity", R"(local function f(...) local t={[1]=1,[2]=...} return t[1],t[2],t[3] end return f(2,3))"},
    {"effect order",
     R"(local log="" local function f(x) log..=x return x end local t={[1]=f("a"),[2]=f("b"),tag=f("c")} return t[1],t[2],t.tag,log)"},
    {"function body commas", R"(local t={[1]=function() local a,b=2,3 return a,b end,[2]=7} return t[1](),t[2])"},
    {"long strings", R"(local t={[1]=[==[{[1]=1,[2]=2}]==],[2]="x"} return t[1],t[2])"},
    {"line comments", "local t={\n[1]=1, -- {[1]=3}\n[2]=2\n} return t[1],t[2]"},
    {"key comment", "local t={[ -- keep this comment\n1]=1,[2]=2} return t[1],t[2]"},
    {"long comments", "local t={--[==[{[1]=3}]==]\n[1]=1,[2]=2} return t[1],t[2]"},
    {"disjoint constructors across nested function blocks", R"(
local function Make(flag)
    if flag then
        local First=({[1]=1,[2]=2})
        local Factory={[1]=function(...)
            local Nested=({[1]=3,[2]=4})
            if ... then return Nested[1],Nested[2] end
            return 0
        end,[2]=5}
        local A,B=Factory[1](true)
        return First[1]+First[2]+A+B,Factory[2]
    end
end
local X,Y=Make(true)
-- } {[1]=90,[2]=99} {
local Last=(({[1]=6,[2]=7}))[2]
return X,Y,Last,"{ ignore }"
)"},
};

void TestFormat(const SourceCase &Case)
{
    for (bool UseCompactArrays : {false, true})
        for (bool UseSpaces : {false, true})
        {
            Options Settings;
            Settings.CompactArrays = UseCompactArrays;
            Settings.SpaceInsideTableBraces = UseSpaces;
            const std::string Output = FormatTables(Case.Source, Settings);
            Check(RunSource(Output) == RunSource(Case.Source), "Does something else:\n" + Output);
        }
}

void CheckFormat(const std::string &Source, const std::string &Expected, const Options &Settings = {})
{
    const std::string Output = FormatTables(Source, Settings);
    Check(Output == Expected, "Expected " + Expected + "\nbut got  " + Output);
}

void TestExactFormat()
{
    CheckFormat("return {[1]=\"hi\",[2]=\"bye\"}", "return { \"hi\",\"bye\" }");
    const std::string Text = "local text='{ [1]=1 }' -- {[1]=2}\nreturn text";
    CheckFormat(Text, Text);
    CheckFormat("return {[1]=1,[2]=nil,[3]=3}", "return { 1,[2]=nil,[3]=3 }");
    for (const char *Source : {"return {[1]=1,[1]=2}", "return {[1]=1,[key]=2}", "return {[1]=1,2}"})
        Check(Contains(FormatTables(Source, {}), "[1]"), std::string("This cannot be shortened: ") + Source);

    Options Settings;
    Settings.SpaceInsideTableBraces = false;
    CheckFormat("return { [1] = \"{ spaced }\", [2] = 2 }", "return {\"{ spaced }\", 2}", Settings);
}

// Tables that are filled later

const char *const FilledTables[] = {
    R"(local t={} t[1]="hi" t[2]="bye" t[4]="later" return t[1],t[2],t[3],t[4])",
    R"(local t={} t[1]="hi" t[2]=nil t[3]="later" return t[1],t[2],t[3])",
    R"(local t; local function observe() return t and "table" or "nil" end t={} t[1]=observe() return t[1])",
    R"(local a={} local b={} a[1]=b b[1]="nested" return a[1][1])",
    R"(local t={} local log="" local function f(x) log..=x return x,x+1 end t[1]=f(1) t[2]=f(2) return t[1],t[2],t[3],log)",
    R"(local t={} local key=1 t[1]="old" t[key]="new" return t[1],t[2])",
    R"(local value=1 local function mutate() value=2 return 3 end local t={} t[1]=value t[2]=mutate() return t[1],t[2],value)",
};

void TestFilledTable(const std::string &Bytecode)
{
    for (bool UseCompactArrays : {false, true})
        for (bool UseTabs : {false, true})
        {
            Options Settings;
            Settings.CompactArrays = UseCompactArrays;
            Settings.UseTabs = UseTabs;
            Settings.SpaceInsideTableBraces = !UseTabs;
            Settings.BlankLinesBetweenGroups = UseTabs ? 2 : 0;
            const std::string Output = Decompile(Bytecode, Settings).Source;
            Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
        }
}
}

void TestTables()
{
    for (const auto &Case : FormatCases)
        RunTest("Table format: " + Case.Name, [&]() { TestFormat(Case); });
    RunTest("Exact table format", TestExactFormat);
    for (const char *Source : FilledTables)
        for (int Optimization : {0, 1, 2})
            for (int Debug : {0, 2})
                RunTest(std::string("Filled table: ") + Source,
                        [&]() { TestFilledTable(CompileLuau(Source, Optimization, Debug)); });
}
}
