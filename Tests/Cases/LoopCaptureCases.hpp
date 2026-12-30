#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline std::vector<SourceCase> LoopCaptureCases()
{
    return {
        {"universal_open_captures_share_loop_identity", R"(
local saved={}
local value=0
while value<3 do
    value+=1
    saved[#saved+1]=function(delta) value+=delta return value end
end
return saved[1](10),saved[2](20),saved[3](30),value
)"},
        {"universal_closed_outer_open_inner_captures", R"(
local saved={}
for outer=1,3 do
    local value=outer*10
    local step=0
    while step<2 do
        value+=1
        saved[#saved+1]=function(delta) value+=delta return value end
        step+=1
    end
end
return saved[1](3),saved[2](0),saved[3](5),saved[4](0),saved[5](7),saved[6](0),saved[1](1)
)"},
        {"universal_literal_prefix_before_open_capture", R"(
local values={11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30}
local saved={}
local captured=nil
local step=0
while step<3 do
    captured=values[step+1]
    saved[#saved+1]=function(delta) captured+=delta return captured end
    step+=1
end
return saved[1](2),saved[2](3),saved[3](4),values[1],values[20]
)"},
        {"generic_loop_changes_outer_local", R"(
local function watch(list)
    local handlers={}
    local alive=0
    for _,item in list do
        local health=item
        handlers[#handlers+1]=function(damage) health-=damage if health<=0 then alive-=1 end return health,alive end
        alive+=1
    end
    local total=alive
    return handlers,function() return alive,total end
end
local handlers,read=watch({10,20,30})
local a,b=handlers[1](10)
local c,d=handlers[3](5)
return a,b,c,d,read()
)"},
        {"generic_loop_captures_with_break_and_continue", R"(
local saved={}
local found=nil
for index,value in ipairs({3,8,5,12,7}) do
    if value==5 then continue end
    local copy=value*2
    saved[#saved+1]=function() copy+=1 found=index return copy,found end
    if value>10 then break end
end
local first=saved[1]()
local second,where=saved[2]()
return #saved,first,second,where,found,(saved[1]())
)"},
        {"nested_generic_loops_share_registers", R"(
local saved={}
local count=0
for name,group in {{1,2},{3,4}} do
    local sum=name
    for _,value in ipairs(group) do
        local own=value
        saved[#saved+1]=function() own+=1 sum+=own count+=1 return own,sum,count end
    end
    local after=sum*10
    count+=after
end
local result={}
for _,get in saved do for _,value in {get()} do result[#result+1]=value end end
return table.concat(result,',')
)"},
        {"copied_code_after_a_loop_exit", R"(
local list={4,12}
local saved={}
local function run(p,q)
    local round=0
    local log={}
    repeat
        round+=1
        if q%4==0 then
            log[#log+1]='a'
        elseif q<q and p~=1 then
            for _,entry in list do if entry%2==0 then continue end log[#log+1]=entry end
            if q<q and q~=4 then continue end
        else
            if p<p and q~=3 then continue end
            if q%2==0 then if p%3==0 then break end end
        end
        for key,entry in list do
            if entry>10 then
                key=math.max(entry,9)
                log[#log+1]=key
            else
                saved[#saved+1]=function() local old=entry entry=5 return old+key end
            end
        end
    until round>=1
    return table.concat(log,',')
end
local a,b=run(4,8),run(7,3)
return a,b,saved[1](),saved[1](),saved[2]()
)"},
    };
}
}
