#pragma once

#include "TestCase.hpp"

#include <vector>

namespace Astra::Tests
{
inline const std::vector<SourceCase> LanguageCases = {
    {"arithmetic", "local x, y = 12, 5; return x+y,x-y,x*y,x/y,x%y,x^y,x//y,-x,not y"},
    {"branch", "local function f(x) local result; if x < 3 then result = x * 2 else result = x + 5 end return result "
               "end return f(2), f(8)"},
    {"numeric_for", "local sum=0; for i=1,10 do sum+=i end; for i=5,1,-2 do sum+=i end return sum"},
    {"while", "local n=0; local sum=0; while n<9 do n+=1; if n==3 then continue end; if n==7 then break end; sum+=n "
              "end return n,sum"},
    {"repeat", "local n=0; repeat n+=1 until n>=5; return n"},
    {"generic",
     "local sum=0; for k,v in ipairs({3,4,5}) do sum+=k*v end; for k,v in {a=2,b=8} do sum+=v end return sum"},
    {"closure_copy", "local seed=17; local function add(x) return seed+x end return add(5)"},
    {"closure_ref", "local n=0; local function inc(x) n+=x; return n end return inc(3),inc(4),n"},
    {"close_scope",
     "local a,b; do local x=10; a=function() x+=1 return x end end do local x=20; b=function() x+=2 return x end end "
     "return a(),b(),a(),b()"},
    {"loop_captures",
     "local f={}; for i=1,4 do local x=i; f[i]=function() x+=1 return x end end return f[1](),f[2](),f[1](),f[4]()"},
    {"recursive", "local function fact(n) if n<=1 then return 1 end return n*fact(n-1) end return fact(6)"},
    {"varargs",
     "local function f(a,...) return a,... end local function g(...) return f(9,...) end return g(2,nil,7,nil)"},
    {"multret", "local function f() return 2,nil,4,nil end local t={1,f()}; local a,b,c,d=f(); return "
                "t[1],t[2],t[3],t[4],a,b,c,d"},
    {"methods", "local t={x=3}; function t:add(n) self.x+=n return self.x end return t:add(5),t:add(2)"},
    {"shortcircuit", "local function f(a,b) return a and b or 9, a==b, a~=b, a<b, a<=b, not(a<b) end return f(2,3)"},
    {"strings",
     "local s='quote\\\" slash\\\\ nul\\000 byte\\255'; local t={['not-key']=s}; return t['not-key'],s..'end',#s"},
    {"side_effects", "local n=0; local function f() n+=1 return n end return f()+f()*f(),n"},
    {"metamethod", "local n=0; local t=setmetatable({}, {__index=function(_,k) n+=1 return n end}); local a=t.x; local "
                   "b=t.y; return a+b,n"},
    {"iter_meta", "local t=setmetatable({}, {__iter=function() return next,{a=2,b=4},nil end}); local sum=0; for k,v "
                  "in t do sum+=v end return sum"},
    {"shadowing", "local function f(x) local result=x; do local x=7; result+=x end return result+x end return f(3)"},
    {"nested_loops", "local sum=0; for i=1,4 do for j=1,5 do if j==2 then continue end if i==3 then break end sum+=i*j "
                     "end end return sum"},
    {"mutable_parameter",
     "local function f(n) local function g() n+=1 return n end local a,b=g(),g() return a,b,n end return f(9)"},
    {"multi_capture", "local a,b=0,0; local function f() a+=1 b+=2 end local function pair() return 5,8 end "
                      "a,b=pair(); f(); return a,b"},
    {"helper_collision", "local function f(...) local Index={...}; local TupleIndex=Index[1]; return "
                         "TupleIndex,Index[2] end return f(4,5)"},
    {"capture_read_order", "local x=0; local function inc() x+=1 end; local function f() local before=x; inc(); return "
                           "before,x end return f()"},
    {"capture_forward", "local x=4; local function outer() return function() x+=3 return x end end local "
                        "a,b=outer(),outer(); return a(),b(),x"},
    {"copy_each_iteration",
     "local t={}; for i=1,4 do t[i]=function() return i end end return t[1](),t[2](),t[3](),t[4]()"},
    {"repeat_continue", "local n,sum=0,0; repeat n+=1; if n%2==0 then continue end; sum+=n until n>8; return sum,n"},
    {"while_nested", "local n,sum=0,0; while n<8 do n+=1; if n<4 then sum+=2 else sum+=3 end end return sum,n"},
    {"branch_returns",
     "local function f(x) if x==1 then return 3 elseif x==2 then return 4 else return 5 end end return f(1),f(2),f(3)"},
    {"call_order",
     "local log=''; local function f(x) log..=x return x end local function sink(...) return ... end local a=f('a'); "
     "local b=f('b'); sink(b,a); return log"},
    {"argument_order",
     "local log=''; local function f(x) log..=x return x end local function sink(...) return ... end local "
     "a,b,c=sink(f('a'),f('b'),f('c')); return log,a,b,c"},
    {"empty_multret", "local function f() end local function g(...) return select('#',...),... end return g(1,f())"},
    {"zero_varargs", "local function f(...) return select('#',...),... end return f()"},
    {"vararg_fixed", "local function f(...) local a,b,c=... return a,b,c end return f(1,nil,3,9)"},
    {"pcall",
     "local ok,n=pcall(function(x) return x+4 end,3); local no=pcall(function() error('test') end); return ok,n,no"},
    {"builtin", "local x=4; return math.max(x,9),math.abs(-x),bit32.band(7,3),string.sub('abcd',2,3)"},
    {"not_nan", "local function f(x) return x<0,x<=0,not(x<0),not(x<=0) end return f(0/0)"},
    {"function_reuse", "local t={}; for i=1,3 do t[i]=function(x) return x+1 end end return t[1](3),t[2](4)"},
    {"member_effects",
     "local n=0; local t=setmetatable({}, {__index=function(_,k) n+=1 return function() n+=10 return n end end}); "
     "local f=t.a; local g=t.b; return f(),g(),n"},
    {"binary_concat", "local function f(x,y,z) return x..y..z end return f('a','b','c')"},
    {"ternary_concat", "local function f(c,n) return '<'..(c and n or 's')..'>' end return "
                       "f(true,'a'),f(false,'a'),f(true,nil),f(nil,false)"},
    {"ternary_or_and",
     "local function f(a,b,c) local x=(a or b) and c; local y=a and b or c; return x,y end "
     "local p,q=f(1,nil,3); local r,s=f(nil,nil,3); local u,v=f(nil,2,false); local w,z=f(false,2,4); "
     "return p,q,r,s,u,v,w,z"},
    {"ternary_effects", "local log=''; local function v(x) log..=tostring(x) return x end "
                        "local a=v(1) and v(false) or v(3); local b=(v(nil) or v(5)) and v(6); return a,b,log"},
    {"constructor_calls", "local function g(...) return ... end local function f(...) local t={g(1,2),x=g(3),g(...)} "
                          "return #t,t[1],t[2],t[3],t[4],t.x end return f(7,8,9)"},
    {"constructor_truncation", "local function two() return 1,2 end local t={two(),(two())} local u={y=two(),two()} "
                               "return #t,t[1],t[2],t[3],#u,u.y,u[2]"},
    {"constructor_varargs",
     "local function f(...) local t={...} local u={0,...} return select('#',...),#t,#u,u[1],u[4] end "
     "return f(4,5,6)"},
    {"inline_closures",
     "local log={} local function on(f) log[#log+1]=f end on(function() return 1 end) "
     "on(function(x) return x*2 end) local t={cb=function() return 3 end} return log[1](),log[2](4),t.cb()"},
    {"generic_loop_capture", "local fs={} for i,v in ipairs({10,20,30}) do fs[i]=function() return v+i end end "
                             "return fs[1](),fs[2](),fs[3]()"},
    {"negated_conditions",
     "local function f(a,b) if not (not a or not b) then return 1 elseif not (a==b) then return 2 "
     "elseif not not a then return 3 end return 4 end return f(1,2),f(nil,2),f(nil,nil),f(false,nil),f(1,1)"},
    {"guarded_setup",
     "local t={} local function get(k) if not t[k] then t[k]=k*2 if t[k]>2 then t.big=(t.big or 0)+1 end end "
     "return t[k] end return get(1),get(2),get(2),get(3),t.big"},
    {"builtin_tail", "local function n(...) return select('#',...) end return n(math.abs(-3)),n(math.max(1,2)),"
                     "n(string.byte('ab',1,2)),n((string.byte('ab',1,2)))"},
    {"import_order", "local n=0 local t=setmetatable({},{__index=function() n+=1 return n*4 end}) "
                     "return math.floor(t.y/3),math.max(t.a,t.b),n"},
    {"logical_chains", "local function f(a,b,c) return (a and (b and c)), (a or (b or c)) end local p,q=f(1,2,3); "
                       "local r,s=f(nil,2,3); local u,v=f(1,false,3); return p,q,r,s,u,v"},
    {"numeric_float_literals", "return 0.1+0.2, 1e-10*3, 123456789.25, -0.5, 2^53"},
    {"yield",
     "local f=coroutine.wrap(function() for i=1,3 do coroutine.yield(i) end return 4 end); return f(),f(),f(),f()"},
    {"cf_enum_chain", "local function f(x) local result; if x==1 or x==2 or x==3 then result=8 elseif x==4 then "
                      "result=9 else return -1 end "
                      "return result+10 end return f(0),f(1),f(2),f(3),f(4),f(5)"},
    {"cf_early_return",
     "local function f(x,y) if x==1 then return 7 end local result=0; if x==2 or x==3 then "
     "if y then result=4 else return 8 end elseif x==4 then result=6 else return 9 end return result+2 end "
     "return f(1,false),f(2,false),f(2,true),f(3,true),f(4,false),f(5,true)"},
    {"cf_boolean_values", "local function f(a,b,c) local x=a and b and c; local y=a or b or c; "
                          "return x,y,if a then b else nil,if a then b else false end "
                          "local out={}; for _,a in {false,0,1} do for _,b in {false,2} do "
                          "local x,y,z,w=f(a,b,3); out[#out+1]=tostring(x)..tostring(y)..tostring(z)..tostring(w) end "
                          "end return table.concat(out,'|')"},
    {"cf_condition_effects", "local log=''; local function test(x) log..=tostring(x); return x==2 or x==4 end "
                             "for i=1,5 do if test(i) or test(i+1) or test(i+2) then log..='T' else log..='F' end "
                             "if test(i) and test(i+1) then log..='Y' end end return log"},
    {"cf_shared_suffix", "local function f(x) local result=0; if x<5 then if x<3 then result=1 else result=2 end "
                         "result+=8 else result=3; result+=8 end return result end return f(1),f(4),f(7)"},
    {"cf_scope_capture",
     "local function f(x) local r; if x then local value=7; r=function() return value end "
     "else local value=9; r=function() return value end end return r() end return f(false),f(true)"},
    {"cf_loop_exit", "local sum=0; for i=1,7 do if i==1 or i==2 then continue end "
                     "if i==5 or i==6 then break end sum+=i end return sum"},
    {"cf_parenthesized_call", "local log=0; local t=setmetatable({}, {__call=function() log+=1 end}); "
                              "local f=function() return t end; (f())(); (f())(); return log"},
    {"cf_names",
     "local Value1=3; local function f(Argument1) local UserInputService=Argument1; "
     "return function(Value2) local Value3=Value2+UserInputService; return Value3+Value1 end end return f(7)(9)"},
    {"cf_method_install", "local t={x=5}; function t:read() return self.x end function t:set(x) self.x=x end "
                          "local a=t:read(); t:set(9); return a,t:read()"},
    {"cf_method_order", "local log=''; local t=setmetatable({}, {__index=function(_,key) log..='lookup'; "
                        "return function(_,x) log..=x end end}); local function f() log..='arg'; return 'call' end "
                        "local x=f(); t:method(x); t:method(f()); return log"},
    {"cf_field_order",
     "local log=''; local t=setmetatable({}, {__newindex=function(_,key,x) log..=key..x end}); "
     "local function f() log..='rhs'; return 'value' end local x=f(); t.field=x; t.field=f(); return log"},
    {"cf_mixed_logic",
     "local function f(a,b,c,d) if not a and b or c and not d then return 1 else return 2 end end "
     "local result=''; for _,a in {false,true} do for _,b in {false,true} do for _,c in {false,true} do "
     "for _,d in {false,true} do result..=f(a,b,c,d) end end end end return result"},
};
}
