#include "Astra/Decompiler.hpp"
#include "Cases/TestCase.hpp"
#include "LuauCompatibility.hpp"
#include "TestGroups.hpp"
#include "TestSupport.hpp"
#include "lua.h"
#include "lualib.h"

namespace Astra::Tests
{
namespace
{
enum class Callee
{
    Original,
    Replacement,
    Builtin,
    Table
};

// Making the bytecode

struct InlineCase
{
    Callee Which = Callee::Original;
    bool HasManyResults = false;
    bool IsMatch = true;
    bool IsNested = false;
};

unsigned AddCallee(Luau::BytecodeBuilder &Builder, bool IsReplacement, bool HasManyResults)
{
    unsigned Function = Builder.beginFunction(1);
    if (IsReplacement)
        Builder.setDebugFunctionName({"Replacement", 11});
    else
        Builder.setDebugFunctionName({"Original", 8});
    auto Increment = Builder.addConstantNumber(IsReplacement ? 20 : 2);
    Builder.emitABC(LOP_ADDK, 1, 0, std::uint8_t(Increment));
    if (HasManyResults)
    {
        Builder.emitABC(LOP_LOADNIL, 2, 0, 0);
        Builder.emitAD(LOP_LOADN, 3, 4);
    }
    Builder.emitABC(LOP_RETURN, 1, HasManyResults ? 4 : 2, 0);
    Builder.endFunction(4, 0);
    return Function;
}

std::string MakeInlinedCall(const InlineCase &Case)
{
    CallFeedbackScope Feedback;
    Luau::BytecodeBuilder Builder;
    unsigned Original = AddCallee(Builder, false, Case.HasManyResults);
    unsigned Replacement = AddCallee(Builder, true, Case.HasManyResults);

    unsigned Main = Builder.beginFunction(0);
    auto OriginalChild = Builder.addChildFunction(Original);
    auto ReplacementChild = Builder.addChildFunction(Replacement);
    if (Case.IsNested)
        Builder.emitABC(LOP_GETUPVAL, 3, 0, 0);

    if (Case.Which == Callee::Builtin || Case.Which == Callee::Table)
    {
        auto Name = Case.Which == Callee::Builtin ? Builder.addConstantString({"tonumber", 8})
                                                  : Builder.addConstantString({"CallableTable", 13});
        Builder.emitABC(LOP_GETGLOBAL, 0, 0, 0);
        Builder.emitAux(unsigned(Name));
    }
    else
        Builder.emitAD(LOP_NEWCLOSURE, 0, Case.Which == Callee::Original ? OriginalChild : ReplacementChild);
    Builder.emitAD(LOP_LOADN, 1, 5);

    auto Guard = Builder.emitLabel();
    Builder.emitAD(LOP_CMPPROTO, 0, 0);
    Builder.emitAux(Case.IsMatch ? 1 : 0xffffffffu);

    auto Increment = Builder.addConstantNumber(2);
    Builder.emitABC(LOP_ADDK, 0, 1, std::uint8_t(Increment));
    if (Case.HasManyResults)
    {
        Builder.emitABC(LOP_LOADNIL, 1, 0, 0);
        Builder.emitAD(LOP_LOADN, 2, 4);
    }
    auto SkipCall = Builder.emitLabel();
    Builder.emitAD(LOP_JUMP, 0, 0);

    auto NormalCall = Builder.emitLabel();
    Builder.emitABC(LOP_CALL, 0, 2, Case.HasManyResults ? 4 : 2);
    auto Return = Builder.emitLabel();
    Builder.emitABC(LOP_RETURN, 0, Case.HasManyResults ? 4 : 2, 0);
    PatchJump(Builder, Guard, NormalCall);
    PatchJump(Builder, SkipCall, Return);
    Builder.endFunction(4, Case.IsNested ? 1 : 0);

    if (Case.IsNested)
    {
        unsigned Outer = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 1, 99);
        Builder.emitAD(LOP_NEWCLOSURE, 0, Builder.addChildFunction(Main));
        Builder.emitABC(LOP_CAPTURE, LCT_VAL, 1, 0);
        Builder.emitABC(LOP_CALL, 0, 1, 0);
        Builder.emitABC(LOP_RETURN, 0, 0, 0);
        Builder.endFunction(4, 0);
        Main = Outer;
    }
    FinishBytecode(Builder, Main);
    return Builder.getBytecode();
}

// The tests

void AddCallableTable(lua_State *State)
{
    lua_newtable(State);
    lua_newtable(State);
    lua_pushcfunction(
        State,
        [](lua_State *Current)
        {
            lua_pushnumber(Current, luaL_checknumber(Current, 2) * 10);
            return 1;
        },
        "CallableTable");
    lua_setfield(State, -2, "__call");
    lua_setmetatable(State, -2);
    lua_setglobal(State, "CallableTable");
}

std::string ExpectedValues(const InlineCase &Case)
{
    switch (Case.Which)
    {
    case Callee::Original:
        return Case.HasManyResults ? "3:1:7;0:;3:1:4;" : "3:1:7;";
    case Callee::Replacement:
        return Case.HasManyResults ? "3:2:25;0:;3:1:4;" : "3:2:25;";
    case Callee::Builtin:
        return Case.HasManyResults ? "3:1:5;0:;0:;" : "3:1:5;";
    case Callee::Table:
        return Case.HasManyResults ? "3:2:50;0:;0:;" : "3:2:50;";
    }
    return {};
}

void TestInlinedCall(const InlineCase &Case)
{
    const std::string Bytecode = MakeInlinedCall(Case);
    const std::string Expected = ExpectedValues(Case);
    Check(RunBytecode(Bytecode, AddCallableTable) == Expected, "The test case itself is wrong");
    for (bool UseStateMachine : {false, true})
        for (unsigned Passes : {0u, 1u, 5u})
        {
            Options Settings;
            Settings.StrictChecks = false;
            Settings.ForceStateMachine = UseStateMachine;
            Settings.AllowFallback = UseStateMachine;
            Settings.OptimizationPasses = Passes;
            const Result Output = Decompile(Bytecode, Settings);
            Check(UseStateMachine || Output.StateMachineFunctions == 0, "Needs a state machine:\n" + Output.Source);
            Check(RunBytecode(CompileLuau(Output.Source), AddCallableTable) == Expected,
                  "Does something else:\n" + Output.Source);
        }
}

void TestComment(bool UseStateMachine, bool UseCompactUpvalues, bool UseComments)
{
    const std::string Bytecode = MakeInlinedCall({.HasManyResults = true, .IsNested = true});
    Options Settings;
    Settings.StrictChecks = false;
    Settings.IncludeHeader = false;
    Settings.ForceStateMachine = UseStateMachine;
    Settings.AllowFallback = UseStateMachine;
    Settings.CompactUpvalues = UseCompactUpvalues;
    Settings.IncludeLineComments = UseComments;
    Settings.IncludeUpvalueComments = UseComments;
    const std::string Output = Decompile(Bytecode, Settings).Source;

    const std::string Comment = "-- Uninlined by Astra";
    const std::size_t Position = Output.find(Comment);
    Check(Position != std::string::npos, "The comment is missing:\n" + Output);
    Check(Output.find(Comment, Position + 1) == std::string::npos, "The comment is there twice:\n" + Output);
    Check(Output.compare(Position + Comment.size(), 1, "\n") == 0 && !Contains(Output, "Upvalues"),
          "The function has other comments too:\n" + Output);
    Check(RunSource(Output) == RunBytecode(Bytecode), "Does something else:\n" + Output);
}
}

void TestInlineFunctions()
{
    for (auto Which : {Callee::Original, Callee::Replacement, Callee::Builtin, Callee::Table})
        for (bool HasManyResults : {false, true})
            for (bool IsMatch : {false, true})
                RunTest("Inlined call", [&]() { TestInlinedCall({Which, HasManyResults, IsMatch}); });
    for (bool UseStateMachine : {false, true})
        for (bool UseCompactUpvalues : {false, true})
            for (bool UseComments : {false, true})
                RunTest("Comment of an inlined function",
                        [&]() { TestComment(UseStateMachine, UseCompactUpvalues, UseComments); });
}
}
