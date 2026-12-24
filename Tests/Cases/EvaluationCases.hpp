#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline const std::vector<SourceCase> EvaluationCases = {
    {"short-circuit-effects", R"(
local log = ""
local function mark(label, value) log ..= label return value end
local a = mark("a", false) and mark("b", 7) or mark("c", 0)
local b = mark("d", nil) or mark("e", "") and mark("f", false)
local c = mark("g", 0) and mark("h", "") or mark("i", 4)
return a, b, c, log
)"},
    {"truthiness-matrix", R"(
local values = {false, 0, "", 7, "x", {}}
local log = ""
local function f(a,b,c)
    local x = a and b or c
    local y = not a or b and c
    if a and (b or not c) then log ..= "a" else log ..= "b" end
    if (a or b) and (not b or c) then log ..= "c" end
    return tostring(x), tostring(y)
end
for i=1,5 do for j=1,5 do local x,y=f(values[i],values[j],nil); log ..= x .. y end end
return log
)"},
    {"diamond-shared-tail", R"(
local function f(a,b,c)
    local x = 0
    if a then
        if b then x=1 elseif c then x=2 else x=3 end
    elseif b then x=4 else x=5 end
    if x % 2 == 0 then x += 10 else x -= 2 end
    return x
end
return f(true,true,false),f(true,false,true),f(true,false,false),f(false,true,true),f(false,false,false)
)"},
    {"nested-early-return", R"(
local function f(x,y)
    if x < 0 then if y then return 1,nil,3 end return 2 end
    if x == 0 then return nil,false end
    if y then if x > 3 then return 4 end else return 5,6 end
    return 7
end
return select('#',f(-1,true)),f(-1,false),f(0,true),f(1,false),f(2,true),f(5,true)
)"},
    {"while-continue-break", R"(
local i,total,log = 0,0,""
while i < 12 do
    i += 1
    if i % 2 == 0 then log ..= "c" continue end
    if i > 8 then break end
    if i < 4 then total += i else total -= i end
    log ..= tostring(i)
end
return i,total,log
)"},
    {"while-short-circuit-condition", R"(
local calls,i,total=0,0,0
local function nextValue() calls+=1 return calls<8 end
while nextValue() and (i<5 or total<3) do
    i+=1
    if i%2==0 then continue end
    total+=i
end
return calls,i,total
)"},
    {"repeat-local-condition", R"(
local i,total = 0,0
repeat
    i += 1
    local stop = i >= 5
    if i % 2 == 0 then total += 10 else total += i end
until stop or total > 20
return i,total
)"},
    {"repeat-continue-break", R"(
local i,total=0,0
repeat
    i+=1
    if i==2 then continue end
    if i==6 then break end
    total+=i
until i>=8
return i,total
)"},
    {"nested-loop-exits", R"(
local total,log=0,""
for i=1,5 do
    if i==2 then continue end
    local j=0
    while j<5 do
        j+=1
        if j==2 then continue end
        if j==4 and i==3 then break end
        total+=i*j
        log..=i..":"..j..";"
    end
    if i==4 then break end
end
return total,log
)"},
    {"numeric-for-dynamic-step", R"(
local calls=0
local function value(x) calls+=1 return x end
local sum=0
for i=value(7),value(-3),value(-2) do
    if i==3 then continue end
    sum+=i
end
return sum,calls
)"},
    {"table-alias-branch-for", R"(
local data={a={1,2,3},b={4,5},c={6,7,8}}
local function f(x,y)
    local t=data.a
    if x then t=data.b elseif y then t=data.c end
    if #t>2 then t[1]+=1 end
    local sum=0
    for _,v in ipairs(t) do if v%2==0 then sum+=v else sum-=v end end
    return sum
end
return f(false,false),f(true,false),f(false,true),data.a[1],data.c[1]
)"},
    {"branch-table-identity", R"(
local a,b={x=1},{x=2}
local function f(flag)
    local first=a
    local second=first
    if flag then first=b else second=b end
    first.x+=3
    second.x+=5
    return first==second,first.x,second.x
end
local x,y,z=f(true)
local p,q,r=f(false)
return x,y,z,p,q,r,a.x,b.x
)"},
    {"generic-iterator-tuples", R"(
local function iter(state,index)
    index+=1
    if index<=state then return index,index*2,index%2==0 and false or nil end
end
local log=""
for i,a,b in iter,5,0 do
    if i==2 then continue end
    log..=i..":"..a..":"..tostring(b)..";"
    if i==4 then break end
end
return log
)"},
    {"generic-iterator-side-effects", R"(
local calls=0
local function make()
    calls+=1
    local function iter(_,i) if i<4 then return i+1,(i+1)*3 end end
    return iter,nil,0
end
local sum=0
for k,v in make() do if k==3 then continue end sum+=v end
return sum,calls
)"},
    {"capture-branch-mutations", R"(
local value=2
local function update(x)
    if x>0 then value+=x else value*=2 end
    return value
end
local function read() return value end
local a=update(3)
local b=read()
local c=update(-1)
return a,b,c,value
)"},
    {"capture-per-iteration-close", R"(
local fs={}
for i=1,5 do
    local n=i
    fs[#fs+1]=function(delta) n+=delta return n end
    if i%2==0 then continue end
    n+=10
end
return fs[1](1),fs[2](2),fs[1](3),fs[5](0)
)"},
    {"capture-after-branch-scope", R"(
local fs={}
for i=1,4 do
    if i%2==0 then
        local n=i
        fs[i]=function() n+=1 return n end
    else
        local n=i*10
        fs[i]=function() n-=1 return n end
    end
end
local n=100
return fs[1](),fs[2](),fs[3](),fs[4](),fs[1](),n
)"},
    {"copy-capture-loop-snapshot", R"(
local fs={}
for i=1,5 do
    local x=i*3
    fs[i]=function() return x end
end
return fs[1](),fs[2](),fs[5]()
)"},
    {"capture-close-detached-mutation", R"(
local modify,read
do
    local n=3
    modify=function() n+=7 end
    read=function() return n end
end
local n=40
modify()
return read(),n
)"},
    {"assignment-evaluation-order", R"(
local log=""
local t={10,20,30}
local function f(label,value) log..=label return value end
local i=1
t[f("a",i)],i,t[f("b",i+1)]=f("c",7),f("d",3),f("e",9)
return log,i,t[1],t[2],t[3]
)"},
    {"metamethod-read-order", R"(
local log=""
local t=setmetatable({}, {__index=function(_,key) log..=key return #log end})
local a=t.x+t.y*t.z
local b=t.q
if b<t.r then b+=t.s end
return a,b,log
)"},
    {"metamethod-branch-effects", R"(
local count=0
local t=setmetatable({}, {__index=function(_,key) count+=1 if key=="a" then return false end return count end})
local x=t.a and t.b or t.c
local y=t.d or t.e
if t.f and t.g then count+=10 end
return x,y,count
)"},
    {"call-argument-order", R"(
local log=""
local function arg(x) log..=x return #log end
local function join(...) return select('#',...),... end
local count,a,b,c=join(arg("a"),arg("b"),arg("c"))
return log,count,a,b,c
)"},
    {"vararg-and-multiple-results", R"(
local function pass(...) return ... end
local function f(flag,...)
    if flag then return pass(nil,...) end
    return pass(...)
end
return select('#',f(true,2,nil,4)),select('#',f(false,nil,3)),f(true,false,nil,5)
)"},
    {"conditional-call-tuples", R"(
local function values(flag) if flag then return 1,nil,3 end return 4,5 end
local function sum(flag)
    local a,b,c=values(flag)
    if b then a+=b else a+=10 end
    return a,b,c
end
local a,b,c=sum(true)
return a,b,c,sum(false)
)"},
    {"loop-carried-diamond", R"(
local a,b,c=1,2,3
for i=1,10 do
    if i%3==0 then a,b=b,a elseif i%2==0 then b,c=c,b else a,c=c,a end
    c+=i
end
return a,b,c
)"},
    {"empty-branch-and-zero-trip", R"(
local n=0
if n==0 then else n=9 end
for i=4,1 do n+=i end
while n<0 do n-=1 end
repeat if n>0 then break end n+=1 until true
return n
)"},
    {"boolean-join-in-loop", R"(
local function f(limit)
    local enabled=false
    local total=0
    for i=1,limit do
        if i%2==0 then enabled=not enabled end
        if enabled and i>2 or not enabled and i<4 then total+=i else total-=i end
    end
    return total,enabled
end
return f(0),f(5),f(9)
)"},
    {"nested-functions-early-return", R"(
local function outer(x)
    local function inner(y)
        if x<0 then return y-x end
        if y==0 then return x end
        return x+y
    end
    local n=0
    for i=1,4 do if i==x then return inner(i),n end n+=inner(i) end
    return inner(0),n
end
local a,b=outer(2)
return a,b,outer(-3)
)"},
    {"method-receiver-branch", R"(
local t={x=3}
function t:add(n)
    if n<0 then return self.x end
    for i=1,n do if i%2==0 then self.x+=i else self.x-=i end end
    return self.x
end
return t:add(4),t:add(-1),t.x
)"},
    {"captured-predicate-loop", R"(
local n,total=0,0
local function advance() n+=1 return n<7 end
while advance() do
    if n==3 then continue end
    total+=n
    if total>15 then break end
end
return n,total
)"},
    {"repeat-nested-loop", R"(
local i,sum=0,0
repeat
    i+=1
    for j=1,4 do if j==i then continue end if j+i>6 then break end sum+=i*j end
until i==5 or sum>70
return i,sum
)"},
    {"elseif-tail-effects", R"(
local log=""
local function f(n)
    local x
    if n==1 then x=11 elseif n==2 then x=22 elseif n==3 then x=33 else x=44 end
    log..=x..";"
    if n%2==0 then return x,log end
    return -x,log
end
local a=f(1)
local b=f(2)
local c=f(3)
return a,b,c,f(4)
)"},
    {"mutable-table-read-across-call", R"(
local t={value=1}
local function bump() t.value+=1 return t.value end
local before=t.value
local a=before+bump()+t.value
local after=t.value
if bump()>2 then t.value+=after end
return before,a,after,t.value
)"},
    {"nil-false-boolean-preservation", R"(
local function f(a,b)
    local x
    if a then x=b else x=false end
    local y=a and b
    local z=a or b
    return x,y,z
end
local a,b,c=f(nil,0)
local d,e,g=f(true,false)
return a,b,c,d,e,g,f(false,nil)
)"},
};
}
