#pragma once

#include <string>
#include <vector>

namespace Astra::Tests
{
struct OptimizationCase
{
    std::string Name;
    std::string Source;
    std::vector<std::string> Expected;
    std::vector<std::string> Forbidden;
};

inline const std::vector<OptimizationCase> InlinedCallCases = {
    {"a helper with early returns",
     R"(
local function clamp(value)
    if value < 0 then
        return 0
    end
    if value > 100 then
        return 100
    end
    return value
end
local function apply(list)
    for index, value in list do
        list[index] = clamp(value * 2)
    end
    return clamp(list[1] - 5)
end
local list = { -4, 30, 70 }
return apply(list), list[1], list[2], list[3]
)",
     {"= clamp(", "return clamp("},
     {}},

    {"a helper that changes a shared variable",
     R"(
local count = 0
local log = {}
local function add(text)
    count += 1
    log[count] = text
end
local function run(names)
    add("start")
    for _, name in names do
        add(name)
    end
    add("stop")
    return count
end
return run({ "a", "b" }), count, table.concat(log, ",")
)",
     {"add(\"start\")", "add(\"stop\")"},
     {}},

    {"several results",
     R"(
local function split(value, size)
    local whole = value // size
    return whole, value - whole * size
end
local function run(seconds)
    local minutes, rest = split(seconds, 60)
    local hours, left = split(minutes, 60)
    return hours, left, rest
end
return run(7384)
)",
     {"= split(Argument1, 60)"},
     {}},

    {"missing results and arguments",
     R"(
local seen = {}
local function find(list, wanted, fallback)
    for index, value in list do
        if value == wanted then
            return index
        end
    end
    if fallback then
        seen[wanted] = true
        return fallback
    end
end
local function run(list)
    local first = find(list, "b")
    local second = find(list, "z")
    local third = find(list, "z", "none")
    return first, second, third
end
local a, b, c = run({ "a", "b" })
return a, b, c, seen.z
)",
     {"find(Argument1, \"b\")", "find(Argument1, \"z\")", "find(Argument1, \"z\", \"none\")"},
     {}},

    {"helpers that use helpers",
     R"(
local function square(x)
    return x * x
end
local function length(x, y)
    return math.sqrt(square(x) + square(y))
end
local function distance(a, b)
    return length(a.x - b.x, a.y - b.y)
end
local function near(a, b)
    return distance(a, b) < 6
end
local p, q = { x = 1, y = 2 }, { x = 4, y = 6 }
return distance(p, q), near(p, q), near(p, { x = 90, y = 0 })
)",
     {"square(Argument1) + square(Argument2)", "return length(", "return distance(Argument1, Argument2) < 6"},
     {}},

    {"options that choose a branch",
     R"(
local log = {}
local function show(text, isError, times)
    if isError then
        text = "error: " .. text
    end
    for _ = 1, times or 1 do
        table.insert(log, text)
    end
end
local function run(name)
    show(name, true, 2)
    show(name, false)
    show(name)
end
run("x")
return table.concat(log, "|")
)",
     {"show(Argument1, true, 2)"},
     {}},

    {"a helper used in deeper functions",
     R"(
local function label(name)
    return "[" .. name .. "]"
end
local function make(prefix)
    return function(list)
        local result = {}
        for index, name in list do
            result[index] = prefix .. label(name)
        end
        return function()
            return label(result[1]) .. result[2]
        end
    end
end
return make(">")({ "a", "b" })()
)",
     {".. label(", "return label("},
     {}},

    {"a condition",
     R"(
local function isReady(player)
    return player ~= nil and player.alive and player.health > 0
end
local function count(players)
    local total = 0
    for _, player in players do
        if isReady(player) and not isReady(player.target) then
            total += 1
        end
    end
    return total
end
return count({ { alive = true, health = 2 }, { alive = false, health = 1 }, { alive = true, health = 0 } })
)",
     {"not isReady(Value)", "isReady(Value.target)"},
     {}},

    {"a helper with its own loop",
     R"(
local function contains(list, wanted)
    for _, value in ipairs(list) do
        if value == wanted then
            return true
        end
    end
    return false
end
local function missing(have, want)
    local result = {}
    for _, name in ipairs(want) do
        if not contains(have, name) then
            table.insert(result, name)
        end
    end
    return #result, result[1]
end
return missing({ "a", "b" }, { "b", "c" })
)",
     {"if contains(Argument1, Value) then"},
     {}},

    {"a result given to the same variable",
     R"(
local function step(value, target)
    if value < target then
        return value + 1
    end
    return value
end
local function run(value)
    value = step(value, 3)
    value = step(value, 3)
    value = step(value, 3)
    return value
end
return run(1), run(9)
)",
     {"step("},
     {}},

    {"a parameter the helper changes",
     R"(
local function trim(text, size)
    size = size or 3
    if #text > size then
        text = string.sub(text, 1, size) .. "."
    end
    return text
end
local function run(name)
    local short = trim(name)
    local long = trim(name, 5)
    return short, long, name
end
return run("abcdefgh")
)",
     {"trim(Argument1)", "trim(Argument1, 5)"},
     {}},

    {"a helper that captures a changing variable",
     R"(
local current = nil
local function getName()
    return current and current.name or "nobody"
end
local function swap(first, second)
    current = first
    local before = getName()
    current = second
    local after = getName()
    current = nil
    return before, after, getName()
end
return swap({ name = "a" }, { name = "b" })
)",
     {"getName()"},
     {}},

    {"many results into fewer variables",
     R"(
local function sides(box)
    return box.left, box.right, box.top
end
local function run(box)
    local left = sides(box)
    local _, right = sides(box)
    return left, right
end
return run({ left = 1, right = 2, top = 3 })
)",
     {"sides(Argument1)"},
     {}},

    {"a table whose fields became constant",
     R"(
local log = {}
local function tween(object, goal)
    table.insert(log, object .. goal.Transparency .. goal.Time)
end
local function setVisible(object, visible)
    tween(object, { Time = 2, Transparency = if visible then 0 else 1 })
end
local function open(pages, wanted)
    for _, page in pages do
        setVisible(page, false)
    end
    setVisible(wanted, true)
end
open({ "a", "b" }, "c")
return table.concat(log, ",")
)",
     {"setVisible(Value)", "setVisible(Argument2, true)"},
     {}},

    {"helpers that only set or read variables",
     R"(
local shaking, power = false, 0
local function stop()
    shaking = false
    power = 0
end
local function getPower()
    return power
end
local function hit(amount)
    if amount > 5 then
        shaking = true
        power = amount
    else
        stop()
    end
    return getPower() + 1
end
return hit(9), shaking, hit(1), shaking, power
)",
     {"        stop()"},
     {}},

    {"a helper that only calls another one",
     R"(
local log = {}
local function put(value)
    log[#log + 1] = tostring(value)
end
local function show(value)
    put(value)
end
local function run(a, b)
    put(a)
    put(b)
    put(a + b)
end
show(0)
run(1, 2)
return table.concat(log, ",")
)",
     {"put(Argument1 + Argument2)"},
     {"show(Argument1)\n    show("}},

    {"a default passed to another function",
     R"(
local log = {}
local function add(name, color)
    table.insert(log, name)
    table.insert(log, color or "white")
end
local function run(name)
    add(name)
    add(name, "red")
    add(name, string.rep("x", 3))
end
run("a")
return table.concat(log, ",")
)",
     {"add(Argument1)", "add(Argument1, \"red\")", "add(Argument1, string.rep(\"x\", 3))"},
     {}},
};

inline const std::vector<OptimizationCase> UnrolledLoopCases = {
    {"a counter in every place",
     R"(
local function fill(list)
    for i = 1, 6 do
        list[i] = i * 3
        list["key" .. i] = 10 - i
    end
    return list
end
local list = fill({})
return list[1], list[6], list.key1, list.key6
)",
     {"for Index = 1, 6 do", "\"key\" .. Index"},
     {}},

    {"counting down",
     R"(
local log = {}
local function countdown()
    for i = 5, 1, -1 do
        table.insert(log, tostring(i))
        table.insert(log, " ")
    end
end
countdown()
return table.concat(log)
)",
     {"for Index = 5, 1, -1 do", "tostring(Index)"},
     {}},

    {"continue and break",
     R"(
local function sum(list)
    local total = 0
    for i = 1, 5 do
        local value = list[i]
        if not value then
            continue
        end
        if value < 0 then
            break
        end
        total += value
    end
    return total
end
return sum({ 1, false, 3, -1, 9 }), sum({ 1, 2, 3, 4, 5 }), sum({})
)",
     {"for Index = 1, 5 do", "continue", "break"},
     {}},

    {"nested loops",
     R"(
local function grid()
    local cells = {}
    for x = 1, 3 do
        for y = 1, 2 do
            cells[x * 10 + y] = x - y
        end
    end
    return cells
end
local cells = grid()
return cells[11], cells[32], cells[21]
)",
     {"for Index = 1, 3 do", "for Index2 = 1, 2 do"},
     {}},

    {"functions made in a loop",
     R"(
local function make()
    local list = {}
    for i = 1, 3 do
        list[i] = function(step)
            return i * step
        end
    end
    return list
end
local list = make()
return list[1](5), list[2](5), list[3](5)
)",
     {"for Index = 1, 3 do"},
     {}},

    {"a loop with an inlined call",
     R"(
local log = {}
local function note(kind, value)
    log[#log + 1] = kind .. value
    log.last = value
end
local function run()
    for i = 1, 4 do
        note("n", i)
    end
    return log.last
end
return run(), table.concat(log, ",")
)",
     {"for Index = 1, 4 do", "note(\"n\", Index)"},
     {}},

    {"returning from the loop",
     R"(
local function find(list, wanted)
    for i = 1, 4 do
        if list[i] == wanted then
            return i, "found"
        end
    end
    return nil, "missing"
end
local list = { "a", "b", "c" }
return find(list, "c"), select(2, find(list, "z"))
)",
     {"for Index = 1, 4 do", "return Index, \"found\""},
     {}},
};

inline const std::vector<OptimizationCase> LookalikeCases = {
    {"a condition with similar parts",
     R"(
local function ready(box)
    if box.gui1 and box.gui2 then
        return 1
    end
    if box.a1 or box.a2 or box.a3 then
        return 2
    end
    return 3
end
return ready({ gui1 = 1, gui2 = 1 }), ready({ a2 = 1 }), ready({})
)",
     {},
     {"for "}},

    {"similar lines",
     R"(
local function reset(box)
    box[1] = 0
    box[2] = 0
    box[3] = 0
    box.x = 1
    box.y = 2
    return box
end
local box = reset({})
return box[1], box[3], box.y
)",
     {},
     {"for "}},

    {"code that only looks like a helper",
     R"(
local function double(value)
    print(value)
    return value * 2
end
local function other(value)
    print(value)
    return value * 3
end
return double(1), other(1)
)",
     {},
     {"local function other(Argument1)\n    double"}},

    {"a helper that is replaced later",
     R"(
local function pick(list)
    return list[1], #list
end
local function first(list)
    return (pick(list))
end
local before = first({ 5, 6 })
local function run(list)
    local value = list[1]
    local size = #list
    return value + size
end
return before, run({ 4, 5, 6 })
)",
     {},
     {"= pick(Argument1)\n    return Value"}},
};
}
