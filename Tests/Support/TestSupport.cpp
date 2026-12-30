#include "TestSupport.hpp"
#include "Astra/Decompiler.hpp"
#include "Luau/Compiler.h"
#include "TestGroups.hpp"
#include "lua.h"
#include "lualib.h"

#include <atomic>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace Astra::Tests
{
namespace
{
std::atomic<unsigned> PassedChecks = 0;
std::atomic<unsigned> FinishedTests = 0;
std::atomic<unsigned> FailedTests = 0;
std::mutex PrintMutex;

using LuauState = std::unique_ptr<lua_State, decltype(&lua_close)>;

void StopEndlessScript(lua_State *State, int GarbageCollection)
{
    unsigned &RemainingCalls = *static_cast<unsigned *>(lua_callbacks(State)->userdata);
    if (GarbageCollection < 0 && --RemainingCalls == 0)
        luaL_error(State, "The script ran for too long");
}

std::string DescribeValue(lua_State *State, int Index)
{
    std::string Text = std::to_string(lua_type(State, Index)) + ':';
    if (lua_isnil(State, Index))
        return Text + ';';
    if (lua_isboolean(State, Index))
        return Text + (lua_toboolean(State, Index) ? "true;" : "false;");

    std::size_t Size = 0;
    const char *Value = lua_tolstring(State, Index, &Size);
    if (!Value)
        throw std::runtime_error("A test script may only return nil, booleans, numbers, and strings");
    return Text + std::to_string(Size) + ':' + std::string(Value, Size) + ';';
}
}

// Checks

void Check(bool Condition, const std::string &Message)
{
    if (!Condition)
        throw std::runtime_error(Message);
    ++PassedChecks;
}

void CheckFails(const std::function<void()> &Action, std::string_view Message)
{
    try
    {
        Action();
    }
    catch (const Error &Failure)
    {
        Check(Contains(Failure.what(), Message),
              "Wrong error message: " + std::string(Failure.what()) + "\nIt should contain: " + std::string(Message));
        return;
    }
    throw std::runtime_error("This should have failed" + (Message.empty() ? "" : " with: " + std::string(Message)));
}

void RunTest(const std::string &Name, const std::function<void()> &Test)
{
    try
    {
        Test();
    }
    catch (const std::exception &Failure)
    {
        ++FailedTests;
        const std::lock_guard Lock(PrintMutex);
        std::cerr << "FAILED: " << Name << '\n' << Failure.what() << "\n\n";
    }
    ++FinishedTests;
}

int FinishTests()
{
    std::cout << FinishedTests << " tests with " << PassedChecks << " checks, " << FailedTests << " failed\n";
    return FailedTests == 0 ? 0 : 1;
}

bool Contains(std::string_view Text, std::string_view Part)
{
    return Text.find(Part) != std::string_view::npos;
}

// Compiling and running scripts

std::string CompileLuau(const std::string &Source, int Optimization, int Debug)
{
    Luau::CompileOptions Options;
    Options.optimizationLevel = Optimization;
    Options.debugLevel = Debug;
    std::string Bytecode = Luau::compile(Source, Options);
    if (Bytecode.empty() || Bytecode.front() == 0)
        throw std::runtime_error("Luau cannot compile this" + Bytecode + "\n" + Source);
    return Bytecode;
}

std::string RunBytecode(const std::string &Bytecode, void (*Prepare)(lua_State *))
{
    LuauState State(luaL_newstate(), lua_close);
    luaL_openlibs(State.get());
    if (Prepare)
        Prepare(State.get());

    unsigned RemainingCalls = 500000;
    lua_callbacks(State.get())->userdata = &RemainingCalls;
    lua_callbacks(State.get())->interrupt = StopEndlessScript;
    if (luau_load(State.get(), "test", Bytecode.data(), Bytecode.size(), 0) != 0 ||
        lua_pcall(State.get(), 0, LUA_MULTRET, 0) != 0)
        throw std::runtime_error("The script failed: " + std::string(lua_tostring(State.get(), -1)));

    std::string Values;
    for (int Index = 1; Index <= lua_gettop(State.get()); ++Index)
        Values += DescribeValue(State.get(), Index);
    return Values;
}

std::string RunSource(const std::string &Source)
{
    return RunBytecode(CompileLuau(Source));
}

void TestAllLevels(const SourceCase &Case)
{
    for (int Optimization : {0, 1, 2})
        for (int Debug : {0, 2})
            for (bool UseStateMachine : {false, true})
            {
                const std::string Level = " (optimization " + std::to_string(Optimization) + ", debug " +
                                          std::to_string(Debug) + (UseStateMachine ? ", state machine)" : ")");
                RunTest(Case.Name + Level,
                        [&]()
                        {
                            const std::string Bytecode = CompileLuau(Case.Source, Optimization, Debug);
                            Options Settings;
                            Settings.ForceStateMachine = UseStateMachine;
                            Settings.AllowFallback = UseStateMachine;
                            const Result Output = Decompile(Bytecode, Settings);

                            Check(!Contains(Output.Source, ";"), "Has a semicolon:\n" + Output.Source);
                            Check(!Contains(Output.Source, "end)("),
                                  "Calls a function right where it is written:\n" + Output.Source);
                            if (!UseStateMachine && Case.Name.starts_with("cf_"))
                                Check(Output.StateMachineFunctions == 0, "Needs a state machine:\n" + Output.Source);

                            const std::string Recompiled = CompileLuau(Output.Source, Optimization, Debug);
                            Check(RunBytecode(Recompiled) == RunBytecode(Bytecode),
                                  "Does something else:\n" + Output.Source);
                        });
            }
}
}
