#include "Astra/Decompiler.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"

namespace Astra::Tests
{
namespace
{
constexpr int NoLocalNames = 1;

std::string DecompileWith(const std::string &Bytecode, VariableNaming Naming, VariableCase Casing)
{
    Options Settings;
    Settings.IncludeHeader = false;
    Settings.IncludeLineComments = false;
    Settings.IncludeUpvalueComments = false;
    Settings.Naming = Naming;
    Settings.Casing = Casing;
    return Decompile(Bytecode, Settings).Source;
}

// Names that the code supports

struct NameCase
{
    std::string Name;
    std::string Source;
    std::vector<std::string> Expected;
    std::vector<std::string> Forbidden;
};

const NameCase NameCases[] = {
    {"events name their parameters",
     "game:GetService('Players').PlayerAdded:Connect(function(p) p.CharacterAdded:Connect(function(c) print(p, c) end) "
     "end)",
     {"function(Player)", "function(Character)", "print(Player, Character)"},
     {"Argument"}},
    {"a function used by an event gets the names too",
     "local function f(p) print(p) end local s = game:GetService('Players') s.PlayerAdded:Connect(f) f(s.LocalPlayer)",
     {"local function f(Player)"},
     {"Argument"}},
    {"names travel through calls",
     "local function f(a, b) for i = 1, 3 do print(a, b, i) end if b then f(a) end end "
     "workspace.Remote.OnServerEvent:Connect(function(p, x) f(p, x) "
     "f(p, x) end)",
     {"local function f(Player,"},
     {}},
    {"an instance is called like its Name",
     "local f = Instance.new('Folder') f.Name = 'leaderstats' f.Parent = workspace print(f)",
     {"local Leaderstats = Instance.new(\"Folder\")"},
     {}},
    {"a Name that is no identifier is not used",
     "local f = Instance.new('Folder') f.Name = '1 + 1' f.Parent = workspace print(f)",
     {"local Folder = Instance.new(\"Folder\")"},
     {}},
    {"items are named after their list",
     "local Quests = require(game.Quests) for id, q in Quests do print(id, q, q) end",
     {"for Key, Quest in Quests do"},
     {"Value"}},
    {"children are named after their folder",
     "local w = script.Parent.Wheels for _, x in w:GetChildren() do print(x, x) end",
     {"for _, Wheel in"},
     {}},
    {"a list is named after its items",
     "local t = {} local function f(h) table.insert(t, h.Died:Connect(print)) end for _, c in t do c:Disconnect() end "
     "return f",
     {"local Connections = {}", "for _, Connection in Connections do"},
     {}},
    {"tagged instances are named after the tag",
     "local s = game:GetService('CollectionService') for _, x in s:GetTagged('Enemy') do print(x, x) end "
     "s:GetInstanceAddedSignal('Enemy'):Connect(function(x) print(x) end)",
     {"for _, Enemy in", "function(Enemy)"},
     {}},
    {"a setter names its value and the variable behind it",
     "local t local m = {} function m.setTarget(x) t = x print(x) end function m.get() return t end return m",
     {"local Target", "setTarget(NewTarget)", "Target = NewTarget"},
     {"Target2"}},
    {"a start time is not called Now",
     "local t = os.clock() task.wait(1) while os.clock() - t < 5 do task.wait() end",
     {"local StartTime = os.clock()"},
     {"Now"}},
    {"a time that changes is the last time",
     "local t = 0 return function() if tick() - t < 2 then return end t = tick() print('x') end",
     {"tick() - LastTime < 2", "LastTime = tick()"},
     {"Now"}},
    {"a guard does not name the result",
     "return function(m) local x = m.Fighter and m.Fighter.Item and m.Fighter.Item.MaxJumps print(x, x) end",
     {"local MaxJumps = "},
     {"local Fighter", "local Item"}},
    {"a fallback keeps the name",
     "local h = workspace.Boss:GetAttribute('Health') or 100 print(h, h)",
     {"local Health = "},
     {}},
    {"a constant fallback gives no name",
     "local s = ... local c = s.A or s.B or CFrame.identity print(c, c)",
     {},
     {"Identity"}},
    {"one unclear argument does not name a parameter",
     "local c = require(script.Config) local function f(n, s) for i = n, 1, -1 do print(s, i) end end "
     "f(c.Intermission, "
     "'a') f(5, 'b')",
     {},
     {"f(Intermission"}},
    {"different values keep a general name",
     "local x if ... then x = workspace.Door else x = workspace.Lamp end print(x, x)",
     {"local Value1"},
     {"Door =", "Lamp ="}},
    {"blocks that do not overlap share a name",
     "do local a = workspace:FindFirstChild('Door') if a then for i = 1, 2 do print(a, i) end end end "
     "return function() local a = workspace:FindFirstChild('Lamp') print(a, a) end, function() local a = "
     "workspace:FindFirstChild('Lamp') print(a, a) end",
     {"local Lamp"},
     {"Lamp2"}},
};

void TestName(const NameCase &Case)
{
    for (int Optimization : {1, 2})
    {
        const std::string Bytecode = CompileLuau(Case.Source, Optimization, NoLocalNames);
        const std::string Output = DecompileWith(Bytecode, VariableNaming::Inferred, VariableCase::Pascal);
        CompileLuau(Output);
        for (const auto &Expected : Case.Expected)
            Check(Contains(Output, Expected), "Should contain " + Expected + ":\n" + Output);
        for (const auto &Forbidden : Case.Forbidden)
            Check(!Contains(Output, Forbidden), "Should not contain " + Forbidden + ":\n" + Output);
    }
}

// Names that could hide other variables

struct HidingCase
{
    std::string Name;
    std::string Source;
};

const HidingCase HidingCases[] = {
    {"members called like globals",
     "local t = {tostring = 1, print = 2, math = 3, type = 4} local a, b, c, d = t.tostring, t.print, t.math, t.type "
     "a += 1 b += 1 c += 1 d += 1 return tostring(a) .. tostring(b) .. math.max(c, d) .. type(a)"},
    {"members called like keywords",
     "local t = {['end'] = 1, ['local'] = 2, ['and'] = 3} local a, b, c = t['end'], t['local'], t['and'] a += b c += a "
     "return a, b, c"},
    {"a parameter and the variable it changes",
     "local t = {} local x = 1 function t.setTarget(v) local old = x x = v return old, v, x end "
     "local a, b, c = t.setTarget(5) return a, b, c, x"},
    {"the same member at several depths",
     "local o = {Item = 1, Next = {Item = 2, Next = {Item = 3}}} local a = o.Item a += 0 local function f() local b = "
     "o.Next.Item b += a local function g() local c = o.Next.Next.Item c += a * b return a, b, c end return g() end "
     "return f()"},
    {"an outer variable declared after the function",
     "local f local r = {} do local function g(o) local Item = o.Item Item += 1 return Item end f = g end local o = "
     "{Item "
     "= 5} local i = o.Item i += 10 r[1] = f(o) r[2] = i return r[1], r[2]"},
    {"blocks next to each other",
     "local o = {Item = 1} local r = 0 do local a = o.Item a += 1 r += a end do local a = o.Item a += 2 r += a end "
     "repeat local a = o.Item a += r r += a until a > 5 return r"},
    {"loops inside loops over the same lists", "local Items = {1, 2, 3} local n = 0 for i, v in Items do for j, w in "
                                               "Items do for k, u in ipairs(Items) do n += i * "
                                               "v + j * w + k * u end end end return n"},
    {"a function called inside itself",
     "local function f(o, d) local Item = o.Item if d > 0 then Item += f({Item = Item + 1}, d - 1) end return Item end "
     "return f({Item = 1}, 4)"},
    {"globals written by the script",
     "Item = 5 local o = {Item = 1} local a = o.Item a += 1 local function f() local b = o.Item b += Item return b end "
     "return a, Item, f()"},
    {"a class with setters",
     "local C = {} C.__index = C function C.new(v) local s = setmetatable({}, C) s.Value = v s.Count = 0 return s end "
     "function C:SetValue(v) local old = self.Value self.Value = v self.Count += 1 return old end local a, b = "
     "C.new(1), "
     "C.new(2) local x = a:SetValue(b.Value) return x, a.Value, a.Count, b.Count"},
};

void TestHiding(const HidingCase &Case)
{
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 1, 2})
        {
            const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
            for (auto Naming : {VariableNaming::Inferred, VariableNaming::Debug, VariableNaming::Generic})
                for (auto Casing :
                     {VariableCase::Pascal, VariableCase::Camel, VariableCase::Snake, VariableCase::Preserve})
                {
                    const std::string Output = DecompileWith(Bytecode, Naming, Casing);
                    Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
                }
        }
}
}

void TestNames()
{
    for (const auto &Case : NameCases)
        RunTest("Name: " + Case.Name, [&]() { TestName(Case); });
    for (const auto &Case : HidingCases)
        RunTest("Hiding: " + Case.Name, [&]() { TestHiding(Case); });
}
}
