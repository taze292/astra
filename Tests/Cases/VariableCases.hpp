#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline std::vector<SourceCase> VariableCases()
{
    return {
        {"parameters that swap their values", R"(
local log = {}
local function emit(...) table.insert(log, table.concat({ ... }, ",")) end
local function gcd(a, b) while b ~= 0 do a, b = b, a % b end return a end
local function rotate(a, b, c)
    for step = 1, 4 do
        a, b, c = c, a, b
        emit(step, a, b, c)
    end
    return a - b * c
end
local function order(low, high)
    if low > high then low, high = high, low end
    emit(low, high)
    return high - low
end
local function fibonacci(n)
    local a, b = 0, 1
    for _ = 1, n do a, b = b, a + b end
    return a
end
local function reverse(list, first, last)
    while first < last do
        list[first], list[last] = list[last], list[first]
        first, last = first + 1, last - 1
    end
    return list, first, last
end
local list, first, last = reverse({ 1, 2, 3, 4, 5 }, 1, 5)
return gcd(48, 18), rotate(1, 2, 3), order(9, 4), order(4, 9), fibonacci(10), table.concat(list, ","), first, last, table.concat(log, "|")
)"},
        {"variables that use a register one after another", R"(
local log, kept = {}, {}
local function emit(...) table.insert(log, table.concat({ ... }, ",")) end
local function f(size)
    do local width = size * 2 emit(width, width) end
    do local name = "n" .. size table.insert(kept, function() name ..= "!" return name end) emit(name) end
    do local sum = 0 for i = 1, size do sum += i end emit(sum, sum) end
    do local left = size - 1 table.insert(kept, function() left -= 1 return left end) emit(left) end
end
f(3) f(4)
return kept[1](), kept[1](), kept[2](), kept[3](), kept[4](), kept[2](), table.concat(log, "|")
)"},
        {"a copy of a parameter that functions keep", R"(
local kept = {}
local function count(n, limit)
    while #kept < limit do
        n = #kept * 2
        local seen = n
        table.insert(kept, function() seen += 1 return seen end)
        n += 1
    end
    return n
end
local last = count(9, 3)
return last, kept[1](), kept[1](), kept[2](), kept[3](), kept[1]()
)"},
        {"empty loops after a loop", R"(
local log = {}
local function emit(...) table.insert(log, table.concat({ ... }, ",")) end
local function drain(limit, kind)
    local count = 0
    local left = 9
    if kind >= 5 then
        left, limit = limit + 1, left
    elseif left > 3 then
        repeat
            count += 1
            for _, item in { count, kind, limit } do
            end
        until count >= limit
        if kind < count then
            for _, item in { kind, count } do
            end
        end
    end
    emit(limit, kind, count, left)
    return count
end
local function visit(list, limit)
    for key, item in list do
        if item <= limit then
            local round = 0
            repeat
                round += 1
            until round >= key
            emit(key, item, round)
            for _, value in { item, limit } do
            end
        end
    end
    return #list
end
return drain(3, 1), drain(2, 7), visit({ 4, 9, 2 }, 5), table.concat(log, "|")
)"},
        {"calls with an open list in unrolled loops", R"(
local log = {}
local function emit(...) table.insert(log, table.concat({ ... }, ",")) end
local function pair() return #log, #log * 2 end
local function half(value) table.insert(log, value) return value * 3 % 97 end
local function f(a, b, c)
    for i = 1, 2 do
        emit(pair())
    end
    for i = 1, 2 do
        if c * 8 ~= a then
            if 4 - (if half(8 - (b * a + b)) == c then b - (6 + (2 - b)) else 9) < i * b - 5 then
                emit(i, a, b)
            end
        end
    end
end
local function g(a, b)
    for i = 1, 3 do
        emit(pair())
    end
    local first, second = a, b
    if second ~= b + half(first + second) then
        repeat
            local last = a
            local total = (b - last - (first - (second + half(first + second)) * second)) * first * half(b)
            a += 1
            emit(last, total)
        until a > 9
        for i = 1, 3 do
        end
    end
    return a
end
f(3, 3, 1) f(8, 1, 4)
return g(7, 5), table.concat(log, "|")
)"},
        {"functions that keep variables from different paths", R"(
local out, fns = {}, {}
local function emit(...) table.insert(out, table.concat({...}, ",")) end
local function get(k) return k * 2 end
local function chain(kind, limit)
    if kind == 1 then
        local count = get(1)
        table.insert(fns, function() count += 1 return count end)
        emit(count)
    elseif kind == 2 then
        local name = "x" .. limit
        table.insert(fns, function() name ..= "y" return name end)
        emit(name)
    elseif kind == 3 then
        local total = 0
        for i = 1, limit do total += i end
        emit(total)
    elseif kind == 4 then
        local list = {limit}
        emit(#list, list[1])
        return #list
    elseif kind == 5 then
        local flag = limit > 2
        table.insert(fns, function() flag = not flag return tostring(flag) end)
        if flag then return "early" end
        emit(tostring(flag))
    end
    local last = get(limit)
    emit(last, last)
    return last
end
for k = 1, 6 do emit(tostring(chain(k, 2))) end
emit(chain(5, 3))
for _, f in fns do emit(f()) end
for _, f in fns do emit(f()) end
return table.concat(out, "|")
)"},
    };
}
}
