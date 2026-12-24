#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline const std::vector<SourceCase> OpenCallCases = {
    {"open_method_nil_holes", R"(
local target={}
function target:collect(...) return select('#',...),... end
local function values() return nil,2,nil,4,nil end
return target:collect("prefix",nil,values())
)"},
    {"open_method_zero_results", R"(
local target={}
function target:collect(...) return select('#',...),... end
local function empty() end
local a=target:collect(empty())
return a,target:collect(nil,7,empty())
)"},
    {"open_method_receiver_mutation", R"(
local first,second={tag="first"},{tag="second"}
local function method(self,...) return self.tag,select('#',...),... end
first.method,second.method=method,method
local target=first
local function change() target=second return 8,nil,10 end
return target:method(change())
)"},
    {"open_method_lookup_order", R"(
local log=""
local target=setmetatable({}, {__index=function(_,key)
    log..="lookup;"
    return function(_,...) log..="call;" return log,select('#',...),... end
end})
local function values() log..="arguments;" return nil,4,nil end
return target:method(values())
)"},
    {"open_method_callee_mutation", R"(
local log=""
local target={}
target.method=function(_,...) log..="old;" return log,select('#',...),... end
local function values()
    log..="arguments;"
    target.method=function() return "new" end
    return 3,nil,5
end
return target:method(values())
)"},
    {"open_method_receiver_and_prefix_effects", R"(
local log=""
local target=setmetatable({}, {__index=function()
    log..="L"
    return function(_,...) log..="M" return log,select('#',...),... end
end})
local function receiver() log..="R" return target end
local function prefix() log..="P" return nil end
local function tail() log..="T" return false,nil,7 end
return receiver():method(prefix(),tail())
)"},
    {"open_method_nested_results", R"(
local log=""
local target={}
function target:values() log..="V" return 2,nil,4 end
function target:collect(...) log..="C" return log,select('#',...),... end
return target:collect(target:values())
)"},
    {"open_method_forward_varargs", R"(
local target={tag="target"}
function target:collect(...) return self.tag,select('#',...),... end
function target:forward(...) return self:collect(...) end
return target:forward(2,nil,false,nil,5)
)"},
    {"open_method_iterator_results", R"(
local target={calls=0}
function target:iterator(...)
    self.calls+=select('#',...)
    return function(_,i) if i<3 then return i+1,(i+1)*2 end end,nil,0
end
local function arguments() return 1,nil,3 end
local sum=0
for k,v in target:iterator(arguments()) do sum+=k*v end
return sum,target.calls
)"},
    {"open_method_yielding_argument", R"(
local first,second={tag="first"},{tag="second"}
local target=first
local function method(self,...) return self.tag,select('#',...),... end
first.method,second.method=method,method
local function values() coroutine.yield("pause") return nil,5 end
local run=coroutine.wrap(function() return target:method(values()) end)
local paused=run()
target=second
return paused,run()
)"},
    {"open_setlist_nil_holes", R"(
local function values() return 3,nil,5,nil end
local t={1,nil,values()}
return table.unpack(t,1,6)
)"},
    {"open_setlist_varargs", R"(
local function pack(...)
    local first={nil,1,...}
    local second={...}
    return first[1],first[2],first[3],first[4],first[5],second[1],second[2],second[3]
end
return pack(3,nil,7)
)"},
    {"open_setlist_successive_producers", R"(
local function values(n) return n,nil,n+1 end
local first={values(3)}
local snapshot=first[1]
local second={values(8)}
return snapshot,first[1],first[2],first[3],second[1],second[2],second[3]
)"},
    {"open_fastcall_assert", R"(
local calls=0
local function values() calls+=1 return true,nil,3,nil end
local function run() return assert(values()) end
local count=select('#',run())
return calls,count,run()
)"},
    {"open_fastcall_pcall", R"(
local function values() return 3,nil,5,nil end
local function collect(...) return select('#',...),... end
return pcall(collect,values())
)"},
    {"open_return_through_close", R"(
local n=0
local function values() n+=1 return n,nil,7 end
return n,values()
)"},
};
}
