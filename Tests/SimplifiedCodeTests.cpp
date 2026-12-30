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

void TestSelfAssignment()
{
    const std::string Source = DecompileCase(CompileLuau(R"LUAU(
local Count, Object = ...
local function Reset()
    Count = Count
    Object.Field = Object.Field
end
return Reset, function() Count += 1 end
)LUAU",
                                                         1, 2),
                                             true);
    Check(!Contains(Source, "Count = Count"), "A variable is still assigned to itself:\n" + Source);
    Check(Contains(Source, "Object.Field = Object.Field"), "Lost a field that can run a metamethod:\n" + Source);
}

// Every operation in every place where its result is not used

const std::string LoggingObjects = R"LUAU(
local Meta = {}
local function New() return setmetatable({}, Meta) end
for _, Name in {"add", "sub", "mul", "div", "idiv", "mod", "pow", "concat", "unm", "call"} do
    Meta["__" .. Name] = function() print(Name) return New() end
end
for _, Name in {"eq", "lt", "le"} do
    Meta["__" .. Name] = function() print(Name) return true end
end
Meta.__len = function() print("len") return 1 end
Meta.__index = function(_, Key) print("index " .. tostring(Key)) return New() end
Meta.__newindex = function(_, Key) print("newindex " .. tostring(Key)) end
Meta.__tostring = function() print("tostring") return "Object" end
local function Run(Name, Function)
    print(Name)
    print((pcall(Function, New(), New(), 5, nil)))
end
)LUAU";

const char *const UnusedValues[] = {
    "A", "N", "Missing", "5", "\"text\"", "{}", "{ A.Field }", "function() return A.Field end",
    "A.Field", "A[1]", "A[N]", "A.Field.Other", "A == B", "A ~= B", "A == 5", "A ~= nil", "N == 5", "not A", "not A.Field",
    "A < B", "A <= B", "A > B", "A >= B", "N > 2", "N < A.Field", "A + B", "A - 1", "2 * A", "A / B", "A // B", "A % B",
    "A ^ 2", "A .. B", "-A", "#A", "N + 1", "-N", "N .. \"text\"", "`{A}`", "A()", "A:Method()", "A.Method(B)", "math.abs(N)",
    "math.abs(Missing)", "string.find(\"text\", \"x\")", "Missing.Field", "Missing[1]", "Missing < 1", "Missing + 1",
    "Missing()", "#Missing", "-Missing", "N.Field.Other", "N < \"text\"", "A.X and A.Y", "A.X or A.Y",
    "N == 5 and A.Field", "N == 6 and A.Field", "Missing and Missing.Field", "Missing or A.Field",
    "if N == 5 then A.X else A.Y", "(A.X and A.Y) or (A == B)", "A.Field or true", "A.Field and false",
};

// VALUE is replaced with each of the values
const char *const UnusedPlaces[] = {
    "if VALUE then end",
    "if not (VALUE) then end",
    "if VALUE then else end",
    "if VALUE then elseif B.Second then end",
    "if (VALUE) and B.Second then end",
    "if (VALUE) or B.Second then end",
    "if (VALUE) or true then end",
    "if not ((VALUE) and false) then end",
    "if VALUE then local Inner = 1 end",
    "local Unused = VALUE",
    "local Unused = 1 Unused = VALUE",
    "local First, Second = VALUE, B.Second",
    "local Unused = VALUE Unused = nil",
    "local Copy = VALUE local Other = Copy",
    "for Index = 1, 2 do local Unused = VALUE end",
    "for Index = 1, 2 do if VALUE then continue end end",
    "while VALUE do break end",
    "repeat local Unused = VALUE until true",
    "repeat until (VALUE) or true",
    "do local Unused = VALUE end print(\"after\")",
    "local Known = false if Known then print(\"never\") local Unused = VALUE end",
    "if N == 5 then return end local Unused = VALUE",
    "local Unused = VALUE return N",
    "local Captured = VALUE local function Reset() Captured = Captured end Reset() Reset()",
    "A.Field = VALUE",
    "N = VALUE",
};

const char *const SelfAssignments[] = {
    "A = A",         "N = N",
    "Missing = Missing",     "A.Field = A.Field",
    "A[1] = A[1]",   "A[N] = A[N]",
    "A.X.Y = A.X.Y", "Missing.Field = Missing.Field",
    "A, B = A, B",   "A, B = B, A print(A == B)",
    "Global = Global", "local Count = N local function Reset() Count = Count end Reset() print(Count)",
};

std::string WriteSample(std::string Statement)
{
    static std::size_t Number = 0;
    return "Run(\"sample " + std::to_string(++Number) + "\", function(A, B, N, Missing)\n" + Statement + "\nend)\n";
}

std::vector<SourceCase> MakeUnusedSamples()
{
    std::vector<SourceCase> Cases;
    for (const std::string Value : UnusedValues)
    {
        SourceCase Case{"unused " + Value, LoggingObjects};
        for (std::string Place : UnusedPlaces)
        {
            Place.replace(Place.find("VALUE"), 5, Value);
            Case.Source += WriteSample(Place);
        }
        Cases.push_back(Case);
    }
    SourceCase Case{"assigned to itself", LoggingObjects};
    for (const char *Statement : SelfAssignments)
        Case.Source += WriteSample(Statement);
    Cases.push_back(Case);
    return Cases;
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
    TestCases(MakeUnusedSamples(), [](const std::string &, const std::string &) {});
    RunTest("Metamethods stay", TestKept);
    RunTest("Variables assigned to themselves", TestSelfAssignment);
    RunTest("Parity turns it off", TestParity);
}
}
