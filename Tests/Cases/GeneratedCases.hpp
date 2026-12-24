#pragma once

#include "TestCase.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Astra::Tests
{
inline std::vector<SourceCase> GeneratedCases()
{
    std::vector<SourceCase> Cases;
    std::uint32_t Seed = 0x7a2ecf19;
    auto Next = [&]()
    {
        Seed ^= Seed << 13;
        Seed ^= Seed >> 17;
        Seed ^= Seed << 5;
        return Seed;
    };
    for (unsigned Index = 0; Index < 48; ++Index)
    {
        auto Constant = [&](unsigned Modulus, unsigned Offset)
        {
            return std::to_string(Next() % Modulus + Offset);
        };
        auto A = Constant(7, 1), B = Constant(5, 1), Limit = Constant(8, 6), Skip = Constant(4, 2);
        std::string Source = "local a,b,total=" + A + "," + B + ",0\nlocal t={2,3,5,7}\nlocal log=\"\"\n";
        Source += "for i=1," + Limit + " do\n";
        Source += "if i%" + Skip + "==0 then a+=i continue end\n";
        Source += "if (a+i)%3==0 then a,b=b,a elseif b%2==0 then b+=i else a-=1 end\n";
        Source += "if a>b and i>3 then total+=a elseif a==b or b<0 then total-=b else total+=b end\n";
        switch (Index % 4)
        {
        case 0:
            Source += "local j=0 while j<3 do j+=1 if j==2 then continue end total+=j*a end\n";
            break;
        case 1:
            Source += "for k,v in ipairs(t) do if k==i%4 then continue end total+=v if total>300 then break end end\n";
            break;
        case 2:
            Source += "local j=0 repeat j+=1 if j==2 then total+=b else total-=a end until j>=3 or total>150\n";
            break;
        case 3:
            Source += "local chosen=t if i%2==0 then chosen={i,a,b} end for _,v in ipairs(chosen) do total+=v end\n";
            break;
        }
        Source += "log..=a..\":\"..b..\";\"\nif total>500 then break end\nend\nreturn a,b,total,log\n";
        Cases.push_back({"generated-" + std::to_string(Index), std::move(Source)});
    }
    return Cases;
}
}
