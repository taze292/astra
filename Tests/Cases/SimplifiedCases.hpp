#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline const std::vector<SourceCase> FlattenedCases = {
    {"rewards", R"LUAU(
local function Reward(player, amount)
    local state = 1
    local total = 0
    while true do
        if state == 1 then
            print("start", player)
            state = 3
        elseif state == 2 then
            total = total * 2
            state = 4
        elseif state == 3 then
            total = total + amount
            if total > 10 then
                state = 2
            else
                state = 4
            end
        elseif state == 4 then
            print("done", total)
            state = 5
        elseif state == 5 then
            return total
        end
    end
end
print(Reward("a", 4), Reward("b", 20))
)LUAU"},
    {"counting loop", R"LUAU(
local function Sum(items)
    local state, i, total = 7, 0, 0
    while state ~= 0 do
        if state == 7 then
            i = 1
            state = 12
        elseif state == 12 then
            state = if i <= #items then 30 else 41
        elseif state == 30 then
            local item = items[i]
            if item.Skip then state = 35 else state = 33 end
        elseif state == 33 then
            total += items[i].Value
            state = 35
        elseif state == 35 then
            i += 1
            state = 12
        elseif state == 41 then
            print("total", total)
            state = 0
        end
    end
    return total
end
print(Sum({{Value=1},{Value=5,Skip=true},{Value=9}}))
)LUAU"},
    {"sorted steps", R"LUAU(
local function Check(hp, armor)
    local s = 512
    local out
    while s do
        if s < 700 then
            if s < 400 then
                out = "dead"
                s = nil
            else
                s = hp <= 0 and 100 or 900
            end
        else
            if s < 1000 then
                s = armor and 1200 or 1500
            elseif s < 1300 then
                out = "armored " .. hp
                s = nil
            else
                out = "alive"
                s = nil
            end
        end
    end
    return out
end
print(Check(0), Check(5, true), Check(8))
)LUAU"},
    {"nested loops", R"LUAU(
local Remote = {FireServer = function(_, ...) print("fire", ...) end}
local function Handle(orders, limit)
    local s, i, n = 100, 1, 0
    repeat
        if s == 100 then
            print("begin")
            s = 200
        elseif s == 200 then
            if i > #orders then s = 500 else s = 300 end
        elseif s == 300 then
            local order = orders[i]
            local t = 1
            while t ~= 0 do
                if t == 1 then
                    if order.Count > limit then t = 2 else t = 3 end
                elseif t == 2 then
                    Remote:FireServer("big", order.Name)
                    t = 0
                elseif t == 3 then
                    n = n + order.Count
                    for k, v in pairs(order.Tags) do
                        if v == "rare" then print("rare", k) end
                    end
                    t = 0
                end
            end
            s = 400
        elseif s == 400 then
            i = i + 1
            s = 200
        end
    until s == 500
    return n
end
print(Handle({{Name="a",Count=2,Tags={"x","rare"}},{Name="b",Count=50,Tags={}}}, 10))
)LUAU"},
    {"closures", R"LUAU(
local function Setup(button, names)
    local st = 3
    local handlers = {}
    local count = 0
    while st > 0 do
        if st == 3 then
            for i, name in ipairs(names) do
                handlers[name] = function()
                    count += 1
                    return i, name, count
                end
            end
            st = 1
        elseif st == 1 then
            button.Click = function() return count end
            st = 2
        elseif st == 2 then
            pcall(function() button.Click() end)
            st = -1
        end
    end
    return handlers
end
local b = {}
local h = Setup(b, {"x", "y"})
print(h.x(), h.y(), b.Click())
)LUAU"},
    {"shop", R"LUAU(
local Remotes, Data = {}, {Coins = 50, Items = {}}
function Remotes.Fire(...) print("remote", ...) end
local function Purchase(player, itemId, prices)
    local step = 8231
    local price, ok
    while step > 0 do
        if step > 5000 then
            if step == 8231 then
                price = prices[itemId]
                if not price then
                    warn("no item", itemId)
                    return false, "missing"
                end
                step = 4100
            elseif step == 6002 then
                Data.Coins -= price
                table.insert(Data.Items, itemId)
                step = 17
            end
        elseif step == 4100 then
            ok = Data.Coins >= price
            if ok then step = 6002 else step = 902 end
        elseif step == 902 then
            Remotes.Fire(player, "poor", price - Data.Coins)
            step = 0
        elseif step == 17 then
            Remotes.Fire(player, "bought", itemId)
            step = 0
        end
    end
    return ok, Data.Coins
end
print(Purchase("p", "sword", {sword = 30})) print(Purchase("p", "axe", {axe = 30})) print(Purchase("p", "x", {}))
)LUAU"},
    {"calculated steps", R"LUAU(
local function Scan(grid, target)
    local st = 10
    local x, y, hits = 1, 1, {}
    while true do
        if st == 10 then
            y = 1
            st = st + 5
        elseif st == 15 then
            if x > #grid then break end
            st = st * 2
        elseif st == 30 then
            local row = grid[x]
            for i, cell in row do
                if cell == 0 then continue end
                if cell == target then
                    hits[#hits + 1] = x .. ":" .. i
                    break
                end
            end
            st = st - 10
        elseif st == 20 then
            x += 1
            if x > 50 then return nil end
            st = st - 10
        end
    end
    return table.concat(hits, ",")
end
print(Scan({{0, 3, 3}, {1}, {3}}, 3), Scan({}, 1))
)LUAU"},
    {"captured variables", R"LUAU(
local function Build(n)
    local s = 1
    local list = {}
    local cur
    while s ~= 0 do
        if s == 1 then
            local i = 1
            local inner = 5
            while inner ~= 0 do
                if inner == 5 then
                    if i > n then inner = 0 else inner = 6 end
                elseif inner == 6 then
                    local captured = i * 2
                    list[i] = function() captured += 1 return captured end
                    inner = 7
                elseif inner == 7 then
                    i += 1
                    inner = 5
                end
            end
            s = 2
        elseif s == 2 then
            cur = list[1]
            s = 3
        elseif s == 3 then
            cur() cur()
            s = 0
        end
    end
    return cur and cur(), list[2] and list[2](), list[3] and list[3]()
end
print(Build(3), Build(1))
)LUAU"},
    {"npc", R"LUAU(
local function Npc(world, npc)
    local id = 0x51
    local target, path, node
    while true do
        if id == 0x33 then
            for _, p in world.Players do
                if p.Health > 0 and (not target or p.Dist < target.Dist) then target = p end
            end
            id = 0x72
        elseif id == 0x72 then
            if not target then
                id = 0x90
            elseif target.Dist < 5 then
                id = 0x15
            else
                id = 0x28
            end
        elseif id == 0x28 then
            path = {}
            local d = target.Dist
            repeat
                d -= 4
                path[#path + 1] = d
            until d < 5
            node = 1
            id = 0x29
        elseif id == 0x29 then
            if node > #path then id = 0x15 else id = 0x2a end
        elseif id == 0x2a then
            print("move", path[node])
            node += 1
            id = 0x29
        elseif id == 0x15 then
            local ok, err = pcall(npc.Attack, npc, target)
            if not ok then warn("attack", err ~= nil) end
            id = 0x91
        elseif id == 0x51 then
            print(npc.Name .. " wakes")
            id = 0x33
        elseif id == 0x90 then
            return "sleep"
        elseif id == 0x91 then
            return "fought", target.Name
        end
    end
end
local npc = {Name = "Orc", Attack = function(self, t) t.Health -= 10 print("hit", t.Name, t.Health) end}
print(Npc({Players = {{Name="A",Health=0,Dist=1},{Name="B",Health=50,Dist=14},{Name="C",Health=9,Dist=30}}}, npc))
print(Npc({Players = {}}, npc))
)LUAU"},
};

inline const std::vector<SourceCase> DeadCodeCases = {
    {"known tests", R"LUAU(
local Workspace = workspace
local function Update(part, dt)
    local k = 7
    k = k * 2
    if k == 3 then
        part.Name = "never"
        while true do print("junk") end
    end
    local flag = false
    if flag then
        warn("debug", dt)
    else
        part.Position = part.Position + dt
    end
    local a = 10
    a = a + 1
    if a > 5 then
        print("go", dt)
    else
        error("bad")
    end
    return part
end
print(Update({Position = 1}, 2).Position)
)LUAU"},
    {"flags", R"LUAU(
local Heartbeat = {Wait = function() return 0.1 end}
local function Anim(part, steps)
    local enabled = true
    local debugMode = false
    local total = 0
    for n = 1, steps do
        if debugMode then print("dbg", n) end
        if enabled then total += Heartbeat.Wait() end
        if not enabled then return -1 end
    end
    while debugMode do print("never") end
    repeat
        total += 1
        if debugMode then break end
    until total > 5
    if nil == part then return 0 end
    local a, b = 1, 2
    a, b = b, a
    if a < b then return "swapped wrong" end
    return math.floor(total), a, b
end
print(Anim({}, 3))
print(Anim(nil, 1))
local s = 2
while s ~= 9 do
    if s == 2 then print("main start") s = 5
    elseif s == 5 then
        local v = select("#", 1, 2, 3)
        if v == 3 then s = 7 else s = 2 end
    elseif s == 7 then print("main end") s = 9 end
end
print("after")
)LUAU"},
    {"junk", R"LUAU(
local Lib = {}
function Lib.Hash(text)
    local seed = 5381
    local salt = 11
    local fake = 0
    for i = 1, #text do
        fake = fake + 3
        if salt % 2 == 0 then
            seed = bit32.bxor(seed, 99)
        else
            seed = (seed * 33 + string.byte(text, i)) % 4294967296
        end
        fake = 4
    end
    if salt < 5 or salt == 12 then
        seed = nil
        for k in pairs(Lib) do Lib[k] = nil end
    end
    local guard = "x"
    if guard == "y" then return 0 end
    return seed
end
function Lib.Check(x)
    local t = setmetatable({}, {__eq = function() print("eq") return true end, __index = function(_, k) print("idx", k) return k end})
    local u = setmetatable({}, getmetatable(t))
    local unused = t.Side
    if t == u then end
    local n = 1
    n = n + (x or 0)
    if n == 1 then print("one") end
    if n ~= nil then print("always?") end
    return n
end
print(Lib.Hash("hello"), Lib.Check(), Lib.Check(3))
)LUAU"},
    {"metamethods", R"LUAU(
local function Guard(self, value)
    local x = 3
    local noise = value.Missing
    if x * x - 1 == 8 then
        self.Value = value
    else
        self.Value = nil
        error("tampered")
    end
    local unusedCall = tostring(value)
    if x > 100 then return "never" end
    if self == value then end
    if self.Hidden then end
    for i = 1, 3 do
        if x == 4 then break end
        print(i)
    end
    return self.Value
end
print(Guard({}, {}) ~= nil)
)LUAU"},
};

inline const std::vector<SourceCase> UnchangedCases = {
    {"open steps", R"LUAU(
local function Vm(code, state)
    local acc = 0
    while true do
        if state == 1 then
            acc += code[state]
            state = code[acc]
        elseif state == 2 then
            print("two", acc)
            state = 3
        elseif state == 3 then
            return acc
        else
            return nil
        end
    end
end
local function Captured(n)
    local state = 1
    local function set(v) state = v end
    while state ~= 0 do
        if state == 1 then
            print("one")
            set(n)
        elseif state == 2 then
            print("two")
            state = 0
        end
    end
end
print(Vm({2, 2, 5}, 1)) Captured(2)
)LUAU"},
    {"shared end", R"LUAU(
local function Run(list, max)
    local pc = 1
    local ticks = 0
    local i = 0
    while true do
        if pc == 1 then
            i += 1
            local item = list[i]
            if item == nil then
                pc = 4
            elseif item > max then
                pc = 2
            else
                pc = 3
            end
            print("scan", i)
        elseif pc == 2 then
            print("over", list[i])
            pc = 1
        elseif pc == 3 then
            print("fine", list[i])
            pc = 1
        elseif pc == 4 then
            break
        end
        ticks += 1
    end
    return ticks
end
print(Run({1, 9, 3}, 5))
)LUAU"},
    {"written by hand", R"LUAU(
local function Round(players)
    local phase = 0
    local timer = 3
    while true do
        if phase == 0 then
            print("lobby")
            if #players >= 2 then phase = 1 end
            players[#players + 1] = "bot"
        elseif phase == 1 then
            timer -= 1
            print("countdown", timer)
            if timer == 0 then phase = 2 end
        elseif phase == 2 then
            print("fight")
            return "done"
        end
    end
end
local function Combo(inputs)
    local step = 1
    for _, key in inputs do
        if step == 1 and key == "Q" then step = 2
        elseif step == 2 and key == "W" then step = 3
        elseif step == 3 and key == "E" then print("combo") step = 1
        else step = 1 end
    end
    return step
end
print(Round({"a"}), Combo({"Q","W","E","Q"}))
)LUAU"},
    {"named steps", R"LUAU(
local function Find(list, name)
    local found = false
    local index = 0
    for i, v in ipairs(list) do
        if v == name then
            found = true
            index = i
            break
        end
    end
    if not found then
        warn("missing", name)
        return nil
    end
    return index
end
local function Loop(queue)
    local running = true
    local tries = 0
    while running do
        local job = table.remove(queue, 1)
        if not job then
            running = false
        else
            tries += 1
            print("job", job)
        end
    end
    return tries
end
local mode = "idle"
local function Machine(steps)
    local state = "idle"
    for n = 1, steps do
        if state == "idle" then
            print("idle", n)
            state = "walk"
        elseif state == "walk" then
            print("walk", n)
            if n % 3 == 0 then state = "run" end
        elseif state == "run" then
            print("run", n)
            state = "idle"
        end
    end
    return state
end
print(Find({"a","b"}, "b"), Loop({1,2}), Machine(7))
)LUAU"},
    {"normal code", R"LUAU(
local Service = {}
Service.__index = Service
function Service.new(name)
    local self = setmetatable({}, Service)
    self.Name = name
    self.Count = 0
    self.Active = false
    return self
end
function Service:Toggle(force)
    local before = self.Active
    if force ~= nil then self.Active = force else self.Active = not before end
    if self.Active == before then return end
    self.Count += 1
    local label = nil
    if self.Count > 2 then label = "many" elseif self.Count == 2 then label = "two" end
    print(self.Name, self.Active, label)
end
local function Clamp(x, lo, hi) if x < lo then return lo elseif x > hi then return hi end return x end
local best, bestDist = nil, math.huge
for i, p in {3, 8, 1, 9} do
    local d = math.abs(p - 7)
    if d < bestDist then best, bestDist = i, d end
end
local s = Service.new("svc")
for i = 1, 4 do s:Toggle(if i == 3 then false else nil) end
print(best, bestDist, Clamp(5, 1, 3), Clamp(0, 1, 3))
local done = false
local tries = 0
repeat tries += 1; if tries == 4 then done = true end until done
print(tries)
)LUAU"},
};
}
