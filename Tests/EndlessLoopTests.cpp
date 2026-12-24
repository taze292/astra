#include "Astra/Decompiler.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"
#include "lua.h"
#include "lualib.h"

#include <memory>
#include <stdexcept>

namespace Astra::Tests
{
namespace
{
struct BranchCase
{
    std::string Name;
    std::string Source;
};

const BranchCase Branches[] = {
    {"nested else", R"(
if X.Core then
    if X.Core.RemoteEvent then
        Trace ..= "A"
        X.Core.RemoteEvent = nil
        table.clear(X.Core)
    else
        Trace ..= "B"
        table.freeze(X.Core)
    end
end
)"},
    {"outer else", R"(
if X.Core then
    if X.Core.RemoteEvent then
        Trace ..= "A"
        table.clear(X.Core)
    end
else
    Trace ..= "B"
    table.freeze(X)
end
)"},
    {"two conditions", R"(
if X.Core and X.Core.RemoteEvent then
    Trace ..= "A"
    X.Core.RemoteEvent = nil
    table.clear(X.Core)
    table.freeze(X.Core)
end
)"},
};

std::string MakeSource(const std::string &Branch, const std::string &Input)
{
    return R"(
Trace = ""
local task = {
    wait = function() Trace ..= "W" end,
    spawn = function() Trace ..= "S" end,
}
local X = )" +
           Input + R"(
task.wait(5)
task.spawn(function()
    task.wait(5)
    while true do end
end)
)" + Branch +
           "\nwhile true do end\n";
}

const char *const StopMessage = "Stopped by the test";

std::string TraceUntilStopped(const std::string &Bytecode)
{
    std::unique_ptr<lua_State, decltype(&lua_close)> State(luaL_newstate(), lua_close);
    luaL_openlibs(State.get());
    unsigned RemainingCalls = 64;
    lua_callbacks(State.get())->userdata = &RemainingCalls;
    lua_callbacks(State.get())->interrupt = [](lua_State *Current, int GarbageCollection)
    {
        unsigned &Remaining = *static_cast<unsigned *>(lua_callbacks(Current)->userdata);
        if (GarbageCollection < 0 && --Remaining == 0)
            luaL_error(Current, "%s", StopMessage);
    };

    if (luau_load(State.get(), "test", Bytecode.data(), Bytecode.size(), 0) != 0)
        throw std::runtime_error(lua_tostring(State.get(), -1));
    Check(lua_pcall(State.get(), 0, 0, 0) != 0, "The endless loop ended");
    const char *Failure = lua_tostring(State.get(), -1);
    Check(Failure && Contains(Failure, StopMessage), Failure ? Failure : "The script failed without a message");

    lua_getglobal(State.get(), "Trace");
    const char *Trace = lua_tostring(State.get(), -1);
    Check(Trace != nullptr, "Nothing happened before the loop");
    return Trace;
}
}

void TestEndlessLoops()
{
    for (const auto &Branch : Branches)
        for (const std::string Input : {"{Core={RemoteEvent=true}}", "{Core={}}", "{}"})
            for (int Optimization : {0, 1, 2})
                for (int Debug : {0, 2})
                    for (unsigned Passes : {0u, 4u})
                        RunTest("Endless loop, " + Branch.Name + ", " + Input + " (optimization " +
                                    std::to_string(Optimization) + ", debug " + std::to_string(Debug) + ", " +
                                    std::to_string(Passes) + " passes)",
                                [&]()
                                {
                                    const std::string Bytecode =
                                        CompileLuau(MakeSource(Branch.Source, Input), Optimization, Debug);
                                    Options Settings;
                                    Settings.OptimizationPasses = Passes;
                                    const Result Output = Decompile(Bytecode, Settings);
                                    Check(Output.StateMachineFunctions == 0, "Needs a state machine");
                                    const std::string Recompiled = CompileLuau(Output.Source, Optimization, Debug);
                                    Check(TraceUntilStopped(Recompiled) == TraceUntilStopped(Bytecode),
                                          "Does something else before the loop:\n" + Output.Source);
                                });
}
}
