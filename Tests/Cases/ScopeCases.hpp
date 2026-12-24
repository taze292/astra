#pragma once

#include "TestCase.hpp"

#include <string>
#include <vector>

namespace Astra::Tests
{
inline std::vector<SourceCase> ScopeCases()
{
    std::vector<SourceCase> Cases;
    std::string Tables = "local result={}\n";
    for (unsigned Index = 1; Index <= 320; ++Index)
        Tables += "do local entry={value=" + std::to_string(Index) +
                  "}; entry.square=entry.value*entry.value; result[" + std::to_string(Index) + "]=entry end\n";
    Tables += "return #result,result[1].value,result[160].square,result[320].square";
    Cases.emplace_back("scope_large_table_values", std::move(Tables));

    std::string Effects =
        "local total=0; local sink=setmetatable({}, {__newindex=function(_,_,value) total+=value.number end})\n";
    for (unsigned Index = 1; Index <= 320; ++Index)
        Effects +=
            "do local value={number=" + std::to_string(Index) + "}; sink[" + std::to_string(Index) + "]=value end\n";
    Effects += "return total";
    Cases.emplace_back("scope_large_effectful_table_writes", std::move(Effects));

    std::string Captures = "local callbacks={}\n";
    for (unsigned Index = 1; Index <= 240; ++Index)
        Captures += "do local value=" + std::to_string(Index) + "; callbacks[" + std::to_string(Index) +
                    "]=function(delta) value+=delta return value end end\n";
    Captures += "return callbacks[1](2),callbacks[120](3),callbacks[240](4),callbacks[1](5)";
    Cases.emplace_back("scope_large_mutable_closure_lifetimes", std::move(Captures));

    std::string Crossed = "local callbacks={}\n";
    for (unsigned Index = 1; Index <= 160; ++Index)
        Crossed += "do local first={value=" + std::to_string(Index) +
                   "}; local second={value=" + std::to_string(Index * 3) +
                   "}; local function read() return first.value+second.value end; callbacks[" + std::to_string(Index) +
                   "]=read end\n";
    Crossed += "return callbacks[1](),callbacks[80](),callbacks[160]()";
    Cases.emplace_back("scope_crossing_capture_intervals", std::move(Crossed));

    std::string Branches =
        "local values={}; local flag=false; local function nextFlag() flag=not flag return flag end\n";
    for (unsigned Index = 1; Index <= 240; ++Index)
        Branches += "do local item; if nextFlag() then item={value=" + std::to_string(Index) +
                    "} else item={value=" + std::to_string(-int(Index)) + "} end; values[" + std::to_string(Index) +
                    "]=item end\n";
    Branches += "return #values,values[1].value,values[120].value,values[240].value,flag";
    Cases.emplace_back("scope_branch_merged_table_lifetimes", std::move(Branches));

    std::string DeadStores =
        "local total=0; local flag=false; local function nextFlag() flag=not flag return flag end\n";
    for (unsigned Index = 1; Index <= 240; ++Index)
        DeadStores += "do local unused; if nextFlag() then unused=" + std::to_string(Index) +
                      "; total+=1 else unused=" + std::to_string(-int(Index)) + "; total+=2 end end\n";
    DeadStores += "return total,flag";
    Cases.emplace_back("scope_unused_branch_stores", std::move(DeadStores));

    std::string ChainCaptures = "local total=0; local flag=false; local callbacks={}\nlocal function nextFlag() "
                                "flag=not flag return flag end\n";
    for (unsigned Index = 1; Index <= 280; ++Index)
        ChainCaptures += "if nextFlag() then total+=1 else total+=2 end\ndo local saved=total; callbacks[" +
                         std::to_string(Index) + "]=function(delta) saved+=delta return saved end end\n";
    ChainCaptures += "return total,callbacks[1](10),callbacks[140](20),callbacks[280](30),callbacks[1](40),flag";
    Cases.emplace_back("scope_crossing_chain_capture_exports", std::move(ChainCaptures));

    std::string ChainEffects =
        "local total=0; local calls=0\nlocal function step(value) calls+=1 return value+calls,value end\n";
    for (unsigned Index = 1; Index <= 520; ++Index)
        ChainEffects += "do local previous; total,previous=step(total); if previous>total then return false end end\n";
    ChainEffects += "return total,calls";
    Cases.emplace_back("scope_crossing_chain_tuple_effects", std::move(ChainEffects));

    Cases.emplace_back("scope_terminal_branch_suffix", R"(
local total=0
for i=1,7 do
    if i%2==0 then total+=1 continue else total+=2 continue end
    total+=1000
end
return total
)");
    return Cases;
}
}
