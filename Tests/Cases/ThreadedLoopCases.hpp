#pragma once

#include "TestCase.hpp"

#include "Luau/BytecodeBuilder.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Astra::Tests
{
inline std::vector<BytecodeCase> ThreadedLoopCases()
{
    std::vector<BytecodeCase> Cases;
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        auto Zero = Builder.addConstantNumber(0);
        auto One = Builder.addConstantNumber(1);
        auto Two = Builder.addConstantNumber(2);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_LOADN, 1, 0);
        Builder.emitAD(LOP_LOADN, 2, 5);
        auto Header = Builder.emitLabel();
        auto Guard = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFNOTLT, 0, 0);
        Builder.emitAux(2);
        Builder.emitABC(LOP_ADDK, 0, 0, std::uint8_t(One));
        Builder.emitABC(LOP_MODK, 3, 0, std::uint8_t(Two));
        auto Even = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPXEQKN, 3, 0);
        Builder.emitAux(unsigned(Zero));
        auto Odd = Builder.emitLabel();
        Builder.emitAD(LOP_JUMP, 0, 0);
        auto EarlyLatch = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPBACK, 0, 0);
        auto Body = Builder.emitLabel();
        Builder.emitABC(LOP_ADD, 1, 1, 0);
        auto FinalLatch = Builder.emitLabel();
        Builder.emitAD(LOP_JUMP, 0, 0);
        auto Exit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        PatchJump(Builder, Guard, Exit);
        PatchJump(Builder, Even, EarlyLatch);
        PatchJump(Builder, Odd, Body);
        PatchJump(Builder, EarlyLatch, Header);
        PatchJump(Builder, FinalLatch, EarlyLatch);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_threaded_backedge", Builder.getBytecode(), "3:1:5;3:1:9;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        auto One = Builder.addConstantNumber(1);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_LOADN, 1, 0);
        Builder.emitAD(LOP_LOADN, 2, 0);
        auto Header = Builder.emitLabel();
        Builder.emitABC(LOP_ADDK, 0, 0, std::uint8_t(One));
        Builder.emitABC(LOP_ADD, 1, 1, 0);
        Builder.emitAD(LOP_LOADN, 3, 5);
        auto EarlierLatch = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFLT, 0, 0);
        Builder.emitAux(3);
        auto FinalLatch = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFNOT, 2, 0);
        Builder.emitABC(LOP_RETURN, 0, 4, 0);
        PatchJump(Builder, EarlierLatch, Header);
        PatchJump(Builder, FinalLatch, Header);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_compound_conditional_latches", Builder.getBytecode(), "3:1:5;3:2:15;3:1:0;"});
    }
    for (unsigned Variant = 0; Variant < 3; ++Variant)
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_LOADN, 1, Variant == 1 ? 0 : 3);
        Builder.emitAD(LOP_LOADN, 2, 1);
        Builder.emitAD(LOP_LOADN, 3, 1);
        Builder.emitABC(LOP_LOADB, 4, Variant == 2 ? 0 : 1, 0);
        auto Choose = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFNOT, 4, 0);
        auto Prepare = Builder.emitLabel();
        Builder.emitAD(LOP_FORNPREP, 1, 0);
        auto Body = Builder.emitLabel();
        Builder.emitABC(LOP_ADD, 0, 0, 3);
        auto Tail = Builder.emitLabel();
        Builder.emitAD(LOP_FORNLOOP, 1, 0);
        auto Epilogue = Builder.emitLabel();
        Builder.emitAD(LOP_JUMP, 0, 0);
        auto Else = Builder.emitLabel();
        Builder.emitAD(LOP_LOADN, 0, 99);
        auto Exit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        PatchJump(Builder, Choose, Else);
        PatchJump(Builder, Prepare, Exit);
        PatchJump(Builder, Tail, Body);
        PatchJump(Builder, Epilogue, Exit);
        Builder.endFunction(5, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_threaded_numeric_exit_" + std::to_string(Variant), Builder.getBytecode(),
                         Variant == 2   ? "3:2:99;"
                         : Variant == 1 ? "3:1:0;"
                                        : "3:1:6;"});
    }
    for (bool Generic : {false, true})
        for (bool DistinctExit : {false, true})
        {
            Luau::BytecodeBuilder Builder;
            unsigned Iterator = 0;
            if (Generic)
            {
                Iterator = AddCountingIterator(Builder);
            }
            auto Main = Builder.beginFunction(0);
            auto Three = Builder.addConstantNumber(3);
            Builder.emitAD(LOP_LOADN, 0, 0);
            if (Generic)
            {
                Builder.emitAD(LOP_NEWCLOSURE, 1, Builder.addChildFunction(Iterator));
                Builder.emitABC(LOP_LOADNIL, 2, 0, 0);
                Builder.emitAD(LOP_LOADN, 3, 0);
            }
            else
            {
                Builder.emitAD(LOP_LOADN, 1, 3);
                Builder.emitAD(LOP_LOADN, 2, 1);
                Builder.emitAD(LOP_LOADN, 3, 1);
            }
            auto Prepare = Builder.emitLabel();
            Builder.emitAD(Generic ? LOP_FORGPREP : LOP_FORNPREP, 1, 0);
            auto Body = Builder.emitLabel();
            auto Value = std::uint8_t(Generic ? 4 : 3);
            Builder.emitABC(LOP_ADD, 0, 0, Value);
            auto FinalIteration = Builder.emitLabel();
            Builder.emitAD(LOP_JUMPXEQKN, Value, 0);
            Builder.emitAux(unsigned(Three));
            auto OrdinaryIteration = Builder.emitLabel();
            Builder.emitAD(LOP_JUMP, 0, 0);
            auto EarlyTail = Builder.emitLabel();
            Builder.emitAD(Generic ? LOP_FORGLOOP : LOP_FORNLOOP, 1, 0);
            if (Generic)
                Builder.emitAux(1);
            if (DistinctExit)
                Builder.emitAD(LOP_LOADN, 0, 99);
            auto EarlyExit = Builder.emitLabel();
            Builder.emitAD(LOP_JUMP, 0, 0);
            auto Tail = Builder.emitLabel();
            Builder.emitAD(Generic ? LOP_FORGLOOP : LOP_FORNLOOP, 1, 0);
            if (Generic)
                Builder.emitAux(1);
            auto Exit = Builder.emitLabel();
            Builder.emitABC(LOP_RETURN, 0, 2, 0);
            PatchJump(Builder, Prepare, Generic ? Tail : Exit);
            PatchJump(Builder, FinalIteration, EarlyTail);
            PatchJump(Builder, OrdinaryIteration, Tail);
            PatchJump(Builder, EarlyTail, Body);
            PatchJump(Builder, EarlyExit, Exit);
            PatchJump(Builder, Tail, Body);
            Builder.endFunction(Generic ? 7 : 4, 0);
            FinishBytecode(Builder, Main);
            std::string Name = DistinctExit ? "bytecode_distinct_" : "bytecode_threaded_";
            Name += Generic ? "generic" : "numeric";
            Name += DistinctExit ? "_tail_exit" : "_duplicate_tail";
            Cases.push_back({Name, Builder.getBytecode(), DistinctExit ? "3:2:99;" : "3:1:6;"});
        }
    for (unsigned Changed = 1; Changed <= 3; ++Changed)
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_LOADN, 1, 3);
        Builder.emitAD(LOP_LOADN, 2, 1);
        Builder.emitAD(LOP_LOADN, 3, 1);
        auto Prepare = Builder.emitLabel();
        Builder.emitAD(LOP_FORNPREP, 1, 0);
        auto Body = Builder.emitLabel();
        Builder.emitABC(LOP_ADD, 0, 0, 3);
        Builder.emitAD(LOP_LOADN, std::uint8_t(Changed), Changed == 1 ? 1 : Changed == 2 ? 4 : 3);
        auto Tail = Builder.emitLabel();
        Builder.emitAD(LOP_FORNLOOP, 1, 0);
        auto Exit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        PatchJump(Builder, Prepare, Exit);
        PatchJump(Builder, Tail, Body);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back(
            {"bytecode_modified_numeric_control_" + std::to_string(Changed), Builder.getBytecode(), "3:1:1;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        auto One = Builder.addConstantNumber(1);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_LOADN, 1, 3);
        auto Header = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFNOTLT, 0, 0);
        Builder.emitAux(1);
        auto Body = Builder.emitLabel();
        Builder.emitABC(LOP_ADDK, 0, 0, std::uint8_t(One));
        auto Tail = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPBACK, 0, 0);
        auto Exit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        auto Dead = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPBACK, 0, 0);
        PatchJump(Builder, Header, Exit);
        PatchJump(Builder, Tail, Header);
        PatchJump(Builder, Dead, Body);
        Builder.endFunction(2, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_threaded_unreachable_loop_predecessor", Builder.getBytecode(), "3:1:3;"});
    }
    for (bool Generic : {false, true})
        for (bool Match : {false, true})
            for (unsigned NormalWrite : {0u, 1u, 2u})
            {
                Luau::BytecodeBuilder Builder;
                unsigned Iterator = 0;
                if (Generic)
                {
                    Iterator = AddCountingIterator(Builder);
                }
                auto Main = Builder.beginFunction(0);
                auto Needle = Builder.addConstantNumber(Match ? 2 : 7);
                if (Generic)
                {
                    Builder.emitAD(LOP_NEWCLOSURE, 1, Builder.addChildFunction(Iterator));
                    Builder.emitABC(LOP_LOADNIL, 2, 0, 0);
                    Builder.emitAD(LOP_LOADN, 3, 0);
                }
                else
                {
                    Builder.emitAD(LOP_LOADN, 1, 3);
                    Builder.emitAD(LOP_LOADN, 2, 1);
                    Builder.emitAD(LOP_LOADN, 3, 1);
                }
                auto Prepare = Builder.emitLabel();
                Builder.emitAD(Generic ? LOP_FORGPREP : LOP_FORNPREP, 1, 0);
                auto Body = Builder.emitLabel();
                Builder.emitAD(LOP_JUMPXEQKN, std::uint8_t(Generic ? 4 : 3), 0);
                Builder.emitAux(unsigned(Needle) | (1u << 31));
                Builder.emitABC(LOP_LOADB, 0, 1, 0);
                auto Matched = Builder.emitLabel();
                Builder.emitAD(LOP_JUMP, 0, 0);
                auto NotMatched = Builder.emitLabel();
                if (NormalWrite)
                    Builder.emitABC(LOP_LOADB, 0, 1, 0);
                auto NormalBreak = Builder.emitLabel();
                if (NormalWrite == 2)
                    Builder.emitAD(LOP_JUMP, 0, 0);
                auto Tail = Builder.emitLabel();
                Builder.emitAD(Generic ? LOP_FORGLOOP : LOP_FORNLOOP, 1, 0);
                if (Generic)
                    Builder.emitAux(1);
                auto Exhausted = Builder.emitLabel();
                Builder.emitABC(LOP_LOADB, 0, 0, 0);
                auto Join = Builder.emitLabel();
                Builder.emitABC(LOP_NOT, 0, 0, 0);
                Builder.emitABC(LOP_RETURN, 0, 2, 0);
                PatchJump(Builder, Prepare, Generic ? Tail : Exhausted);
                PatchJump(Builder, Body, NotMatched);
                PatchJump(Builder, Matched, Join);
                PatchJump(Builder, Tail, Body);
                if (NormalWrite == 2)
                    PatchJump(Builder, NormalBreak, Exhausted);
                Builder.endFunction(Generic ? 7 : 4, 0);
                FinishBytecode(Builder, Main);
                Cases.push_back({std::string(NormalWrite ? "bytecode_modified_" : "bytecode_threaded_") +
                                     (Generic ? "generic" : "numeric") + "_skipped_default_" +
                                     (Match ? "match" : "miss") + (NormalWrite == 2 ? "_early_break" : ""),
                                 Builder.getBytecode(), Match && NormalWrite != 2 ? "1:false;" : "1:true;"});
            }
    for (bool Early : {false, true})
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        auto One = Builder.addConstantNumber(1);
        auto Nine = Builder.addConstantNumber(9);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitABC(LOP_LOADB, 1, Early ? 1 : 0, 0);
        Builder.emitAD(LOP_LOADN, 3, 3);
        auto Header = Builder.emitLabel();
        Builder.emitAD(LOP_LOADN, 2, 7);
        Builder.emitABC(LOP_ADDK, 0, 0, std::uint8_t(One));
        auto Choice = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFNOT, 1, 0);
        auto EarlyExit = Builder.emitLabel();
        Builder.emitAD(LOP_JUMP, 0, 0);
        auto Check = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIFLT, 0, 0);
        Builder.emitAux(3);
        Builder.emitAD(LOP_LOADN, 2, 9);
        auto Join = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPXEQKN, 2, 0);
        Builder.emitAux(unsigned(Nine) | (1u << 31));
        Builder.emitABC(LOP_ADDK, 2, 2, std::uint8_t(One));
        auto Done = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 2, 2, 0);
        PatchJump(Builder, Choice, Check);
        PatchJump(Builder, EarlyExit, Join);
        PatchJump(Builder, Check, Header);
        PatchJump(Builder, Join, Done);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({std::string("bytecode_threaded_natural_header_default_") + (Early ? "early" : "normal"),
                         Builder.getBytecode(), Early ? "3:1:7;" : "3:2:10;"});
    }
    return Cases;
}
}
