#pragma once

#include "TestCase.hpp"

#include "Luau/BytecodeBuilder.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Astra::Tests
{
inline std::vector<BytecodeCase> HandwrittenBytecodeCases()
{
    std::vector<BytecodeCase> Cases;
    for (bool ReturnPrefix : {false, true})
    {
        Luau::BytecodeBuilder Builder;
        auto Collector = Builder.beginFunction(0, true);
        Builder.emitABC(LOP_PREPVARARGS, 0, 0, 0);
        Builder.emitABC(LOP_GETVARARGS, 0, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 0, 0);
        Builder.endFunction(1, 0);
        auto Producer = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 1);
        Builder.emitABC(LOP_SETUPVAL, 0, 0, 0);
        Builder.emitAD(LOP_LOADN, 0, 7);
        Builder.emitABC(LOP_LOADNIL, 1, 0, 0);
        Builder.emitAD(LOP_LOADN, 2, 9);
        Builder.emitABC(LOP_RETURN, 0, 4, 0);
        Builder.endFunction(3, 1);
        auto Main = Builder.beginFunction(0);
        auto CollectorIndex = Builder.addChildFunction(Collector);
        auto ProducerIndex = Builder.addChildFunction(Producer);
        unsigned Prefix = ReturnPrefix ? 0 : 1;
        if (!ReturnPrefix)
            Builder.emitAD(LOP_NEWCLOSURE, 0, CollectorIndex);
        Builder.emitAD(LOP_LOADN, std::uint8_t(Prefix), 0);
        Builder.emitAD(LOP_NEWCLOSURE, std::uint8_t(Prefix + 1), ProducerIndex);
        Builder.emitABC(LOP_CAPTURE, LCT_REF, std::uint8_t(Prefix), 0);
        Builder.emitABC(LOP_CALL, std::uint8_t(Prefix + 1), 1, 0);
        if (!ReturnPrefix)
        {
            Builder.emitABC(LOP_CALL, 0, 0, 0);
            Builder.emitABC(LOP_CLOSEUPVALS, 0, 0, 0);
        }
        Builder.emitABC(LOP_RETURN, 0, 0, 0);
        Builder.endFunction(5, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({ReturnPrefix ? "bytecode_open_mutable_return_prefix" : "bytecode_open_mutable_argument",
                         Builder.getBytecode(), "3:1:1;3:1:7;0:;3:1:9;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Old = Builder.beginFunction(0, true);
        Builder.emitABC(LOP_PREPVARARGS, 0, 0, 0);
        Builder.emitAD(LOP_LOADN, 0, 1);
        Builder.emitABC(LOP_GETVARARGS, 1, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 0, 0);
        Builder.endFunction(2, 0);
        auto Replacement = Builder.beginFunction(0, true);
        Builder.emitABC(LOP_PREPVARARGS, 0, 0, 0);
        Builder.emitAD(LOP_LOADN, 0, 9);
        Builder.emitABC(LOP_GETVARARGS, 1, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 0, 0);
        Builder.endFunction(2, 0);
        auto Producer = Builder.beginFunction(0);
        Builder.emitAD(LOP_NEWCLOSURE, 0, Builder.addChildFunction(Replacement));
        Builder.emitABC(LOP_SETUPVAL, 0, 0, 0);
        Builder.emitAD(LOP_LOADN, 0, 7);
        Builder.emitAD(LOP_LOADN, 1, 8);
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        Builder.endFunction(2, 1);
        auto Main = Builder.beginFunction(0);
        auto OldIndex = Builder.addChildFunction(Old);
        auto ProducerIndex = Builder.addChildFunction(Producer);
        Builder.emitAD(LOP_NEWCLOSURE, 0, OldIndex);
        Builder.emitAD(LOP_NEWCLOSURE, 1, ProducerIndex);
        Builder.emitABC(LOP_CAPTURE, LCT_REF, 0, 0);
        Builder.emitABC(LOP_CALL, 1, 1, 0);
        Builder.emitABC(LOP_CALL, 0, 0, 0);
        Builder.emitABC(LOP_CLOSEUPVALS, 0, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 0, 0);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_open_mutable_callee", Builder.getBytecode(), "3:1:9;3:1:7;3:1:8;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto First = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 7);
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        Builder.endFunction(1, 0);
        auto Second = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 9);
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        Builder.endFunction(1, 0);
        auto Main = Builder.beginFunction(0);
        auto FirstIndex = Builder.addChildFunction(First);
        auto SecondIndex = Builder.addChildFunction(Second);
        Builder.emitAD(LOP_NEWCLOSURE, 0, FirstIndex);
        Builder.emitAD(LOP_NEWCLOSURE, 1, SecondIndex);
        Builder.emitABC(LOP_MOVE, 2, 0, 0);
        Builder.emitABC(LOP_CALL, 2, 1, 0);
        Builder.emitABC(LOP_MOVE, 3, 2, 0);
        Builder.emitABC(LOP_MOVE, 4, 1, 0);
        Builder.emitABC(LOP_CALL, 4, 1, 0);
        Builder.emitABC(LOP_RETURN, 3, 2, 0);
        Builder.endFunction(5, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_open_pack_snapshot", Builder.getBytecode(), "3:1:7;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Iterator = Builder.beginFunction(2);
        auto One = Builder.addConstantNumber(1);
        Builder.emitAD(LOP_LOADN, 2, 3);
        Builder.emitAD(LOP_JUMPIFNOTLT, 1, 3);
        Builder.emitAux(2);
        Builder.emitABC(LOP_ADDK, 0, 1, std::uint8_t(One));
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        Builder.emitABC(LOP_LOADNIL, 0, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        Builder.endFunction(3, 0);
        auto Main = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_NEWCLOSURE, 1, Builder.addChildFunction(Iterator));
        Builder.emitABC(LOP_LOADNIL, 2, 0, 0);
        Builder.emitAD(LOP_LOADN, 3, 0);
        Builder.emitAD(LOP_FORGPREP, 1, 1);
        Builder.emitABC(LOP_ADD, 0, 0, 4);
        Builder.emitAD(LOP_FORGLOOP, 1, -2);
        Builder.emitAux(1);
        Builder.emitABC(LOP_MOVE, 1, 3, 0);
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        Builder.endFunction(8, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_observable_iterator_control", Builder.getBytecode(), "3:1:6;0:;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 0, 3);
        Builder.emitAD(LOP_LOADN, 1, 1);
        Builder.emitAD(LOP_LOADN, 2, 1);
        Builder.emitAD(LOP_LOADN, 3, 0);
        Builder.emitAD(LOP_FORNPREP, 0, 2);
        Builder.emitABC(LOP_ADD, 3, 3, 2);
        Builder.emitAD(LOP_FORNLOOP, 0, -2);
        Builder.emitABC(LOP_MOVE, 0, 3, 0);
        Builder.emitABC(LOP_MOVE, 1, 2, 0);
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_observable_numeric_control", Builder.getBytecode(), "3:1:6;3:1:4;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Getter = Builder.beginFunction(0);
        Builder.emitABC(LOP_GETUPVAL, 0, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        Builder.endFunction(1, 1);
        auto Iterator = Builder.beginFunction(2);
        auto One = Builder.addConstantNumber(1);
        auto Two = Builder.addConstantNumber(2);
        Builder.emitAD(LOP_LOADN, 2, 3);
        Builder.emitAD(LOP_JUMPIFNOTLT, 1, 4);
        Builder.emitAux(2);
        Builder.emitABC(LOP_ADDK, 0, 1, std::uint8_t(One));
        Builder.emitABC(LOP_MULK, 1, 0, std::uint8_t(Two));
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        Builder.emitABC(LOP_LOADNIL, 0, 0, 0);
        Builder.emitABC(LOP_LOADNIL, 1, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        Builder.endFunction(3, 0);
        auto Main = Builder.beginFunction(0);
        Builder.emitAD(LOP_LOADN, 6, 17);
        Builder.emitAD(LOP_NEWCLOSURE, 1, Builder.addChildFunction(Getter));
        Builder.emitABC(LOP_CAPTURE, LCT_REF, 6, 0);
        Builder.emitABC(LOP_CLOSEUPVALS, 6, 0, 0);
        Builder.emitAD(LOP_LOADN, 0, 0);
        Builder.emitAD(LOP_NEWCLOSURE, 2, Builder.addChildFunction(Iterator));
        Builder.emitABC(LOP_LOADNIL, 3, 0, 0);
        Builder.emitAD(LOP_LOADN, 4, 0);
        Builder.emitAD(LOP_FORGPREP, 2, 1);
        Builder.emitABC(LOP_ADD, 0, 0, 6);
        Builder.emitAD(LOP_FORGLOOP, 2, -2);
        Builder.emitAux(2);
        Builder.emitABC(LOP_CLOSEUPVALS, 0, 0, 0);
        Builder.emitABC(LOP_MOVE, 2, 1, 0);
        Builder.emitABC(LOP_CALL, 2, 1, 2);
        Builder.emitABC(LOP_MOVE, 1, 2, 0);
        Builder.emitABC(LOP_RETURN, 0, 3, 0);
        Builder.endFunction(9, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_closed_capture_reused_by_loop", Builder.getBytecode(), "3:2:12;3:2:17;"});
    }
    {
        Luau::BytecodeBuilder Builder;
        auto Getter = Builder.beginFunction(0);
        Builder.emitABC(LOP_GETUPVAL, 0, 0, 0);
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        Builder.endFunction(1, 1);
        auto Main = Builder.beginFunction(0);
        Builder.emitABC(LOP_NEWTABLE, 0, 0, 0);
        Builder.emitAux(0);
        Builder.emitAD(LOP_LOADN, 1, 3);
        Builder.emitAD(LOP_LOADN, 2, 1);
        Builder.emitAD(LOP_LOADN, 3, 1);
        auto Prepare = Builder.emitLabel();
        Builder.emitAD(LOP_FORNPREP, 1, 0);
        auto Body = Builder.emitLabel();
        Builder.emitABC(LOP_MOVE, 4, 3, 0);
        Builder.emitAD(LOP_NEWCLOSURE, 5, Builder.addChildFunction(Getter));
        Builder.emitABC(LOP_CAPTURE, LCT_REF, 4, 0);
        Builder.emitABC(LOP_SETTABLE, 5, 0, 3);
        auto Tail = Builder.emitLabel();
        Builder.emitAD(LOP_FORNLOOP, 1, 0);
        auto End = Builder.emitLabel();
        Builder.emitABC(LOP_CLOSEUPVALS, 4, 0, 0);
        for (unsigned R = 1; R <= 3; ++R)
        {
            Builder.emitABC(LOP_GETTABLEN, std::uint8_t(R), 0, std::uint8_t(R - 1));
            Builder.emitABC(LOP_CALL, std::uint8_t(R), 1, 2);
        }
        Builder.emitABC(LOP_RETURN, 1, 4, 0);
        PatchJump(Builder, Prepare, End);
        PatchJump(Builder, Tail, Body);
        Builder.endFunction(7, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_loop_capture_without_close", Builder.getBytecode(), "3:1:3;3:1:3;3:1:3;"});
    }
    return Cases;
}
}
