#include "BehaviorTrace.hpp"

#include "TestSupport.hpp"

#include "lua.h"
#include "lualib.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace Astra::Tests
{
namespace
{
constexpr std::size_t MaxEventBytes = 60000;
const char *const StopMessage = "Stopped by the test";

struct Recorder
{
    BehaviorTrace Trace;
    unsigned RemainingSteps = 0;
    unsigned Choices = 0x2545f491;
};

Recorder &RecorderOf(lua_State *State)
{
    return *static_cast<Recorder *>(lua_callbacks(State)->userdata);
}

void StopIfNeeded(lua_State *State)
{
    if (RecorderOf(State).Trace.IsStopped)
        luaL_error(State, "%s", StopMessage);
}

std::string Describe(lua_State *State, int Index)
{
    switch (lua_type(State, Index))
    {
    case LUA_TNIL:
        return "nil";
    case LUA_TBOOLEAN:
        return lua_toboolean(State, Index) ? "true" : "false";
    case LUA_TNUMBER:
    {
        const double Number = lua_tonumber(State, Index);
        if (std::isnan(Number))
            return "nan";
        char Text[40];
        std::snprintf(Text, sizeof(Text), "%.14g", Number);
        return Text;
    }
    case LUA_TSTRING:
        return '"' + std::string(lua_tostring(State, Index)) + '"';
    case LUA_TTABLE:
    {
        lua_pushvalue(State, Index);
        lua_rawgetfield(State, -1, "ObjectName");
        const char *Name = lua_type(State, -1) == LUA_TSTRING ? lua_tostring(State, -1) : nullptr;
        std::string Text = Name ? Name : "table";
        lua_pop(State, 2);
        return Text;
    }
    default:
        return lua_typename(State, lua_type(State, Index));
    }
}

void AddEvent(lua_State *State, const std::string &Text)
{
    auto &Current = RecorderOf(State);
    if (!Current.Trace.IsStopped)
        Current.Trace.Events += Text + '\n';
    Current.Trace.IsStopped |= Current.Trace.Events.size() > MaxEventBytes;
}

int Log(lua_State *State)
{
    std::string Text;
    for (int Index = 1; Index <= lua_gettop(State); ++Index)
        Text += (Index > 1 ? " " : "") + Describe(State, Index);
    AddEvent(State, Text);
    StopIfNeeded(State);
    return 0;
}

int Choose(lua_State *State)
{
    auto &Current = RecorderOf(State);
    Current.Choices = Current.Choices * 1664525 + 1013904223;
    AddEvent(State, "Choose " + Describe(State, 1));
    StopIfNeeded(State);
    lua_pushboolean(State, (Current.Choices >> 16) % 100 < 62);
    return 1;
}

const char *const Prelude = R"LUAU(
local Meta = {}
function Object(Name) return setmetatable({ ObjectName = Name }, Meta) end
for _, Name in {"add", "sub", "mul", "div", "idiv", "mod", "pow", "concat", "unm", "call"} do
    Meta["__" .. Name] = function(First, Second)
        Log(Name, First, Second)
        return Object(Name)
    end
end
for _, Name in {"eq", "lt", "le"} do
    Meta["__" .. Name] = function(First, Second) return Choose(Name) end
end
function Meta.__len(Self) Log("len", Self) return 3 end
function Meta.__index(Self, Key)
    Log("index", Self, Key)
    if Key == "Method" then
        return function(_, ...) Log("Method", ...) return ... end
    end
    return if Key == "Missing" then nil else Object(tostring(Key))
end
function Meta.__newindex(Self, Key, Value) Log("newindex", Self, Key, Value) end
function Each(Count)
    return function(_, Index)
        Log("each", Index)
        Index = (Index or 0) + 1
        if Index <= Count then return Index, Index * 2 end
        return nil
    end, "State", nil
end
function Values(...) Log("Values", ...) return ... end
Global = 1
)LUAU";

std::string WithoutPosition(std::string Message)
{
    for (std::size_t Start = 0; Message.compare(Start, 5, "test:") == 0;)
    {
        const std::size_t End = Message.find(": ", Start + 5);
        if (End == std::string::npos)
            break;
        Message.erase(Start, End + 2);
    }
    return Message;
}

int RemovePosition(lua_State *State)
{
    if (lua_type(State, 1) == LUA_TSTRING)
        lua_pushstring(State, WithoutPosition(lua_tostring(State, 1)).c_str());
    return 1;
}

int ProtectedCall(lua_State *State)
{
    luaL_checkany(State, 1);
    const int Status = lua_pcall(State, lua_gettop(State) - 1, LUA_MULTRET, 0);
    StopIfNeeded(State);
    lua_pushboolean(State, Status == 0);
    lua_insert(State, 1);
    if (Status != 0)
    {
        lua_pushcfunction(State, RemovePosition, "RemovePosition");
        lua_insert(State, -2);
        lua_call(State, 1, 1);
    }
    return lua_gettop(State);
}

void Load(lua_State *State, const std::string &Bytecode)
{
    if (luau_load(State, "=test", Bytecode.data(), Bytecode.size(), 0) != 0)
        throw std::runtime_error("The script cannot be loaded: " + std::string(lua_tostring(State, -1)));
}
}

bool BehaviorTrace::IsSameAs(const BehaviorTrace &Other) const
{
    if (!IsStopped || !Other.IsStopped)
        return IsStopped == Other.IsStopped && Events == Other.Events;
    const std::size_t Size = std::min(Events.size(), Other.Events.size());
    return Events.compare(0, Size, Other.Events, 0, Size) == 0;
}

BehaviorTrace TraceBehavior(const std::string &Bytecode, unsigned MaxSteps)
{
    static const std::string PreludeCode = CompileLuau(Prelude, 1, 0);
    Recorder Current;
    std::unique_ptr<lua_State, decltype(&lua_close)> Owner(luaL_newstate(), lua_close);
    lua_State *State = Owner.get();
    luaL_openlibs(State);
    lua_callbacks(State)->userdata = &Current;
    lua_callbacks(State)->debugstep = [](lua_State *Thread, lua_Debug *)
    {
        auto &Active = RecorderOf(Thread);
        if (Active.RemainingSteps == 0 || --Active.RemainingSteps == 0)
            Active.Trace.IsStopped = true;
        StopIfNeeded(Thread);
    };
    lua_pushcfunction(State, Log, "Log");
    lua_setglobal(State, "Log");
    lua_pushcfunction(State, Choose, "Choose");
    lua_setglobal(State, "Choose");
    lua_pushcfunction(State, ProtectedCall, "pcall");
    lua_setglobal(State, "pcall");
    Load(State, PreludeCode);
    lua_call(State, 0, 0);

    Current.RemainingSteps = MaxSteps;
    lua_singlestep(State, true);
    Load(State, Bytecode);
    const int Status = lua_pcall(State, 0, LUA_MULTRET, 0);
    if (Current.Trace.IsStopped)
        return Current.Trace;
    if (Status != 0)
        AddEvent(State, "error " + WithoutPosition(lua_type(State, -1) == LUA_TSTRING ? lua_tostring(State, -1)
                                                                                      : Describe(State, -1)));
    else
        for (int Index = 1; Index <= lua_gettop(State); ++Index)
            AddEvent(State, "result " + Describe(State, Index));
    return Current.Trace;
}
}
