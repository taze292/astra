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
    };
}
}
