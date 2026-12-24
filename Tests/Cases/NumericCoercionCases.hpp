#pragma once

#include "TestCase.hpp"

#include "Luau/BytecodeBuilder.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Astra::Tests
{
inline std::vector<BytecodeCase> NumericCoercionCases()
{
    std::vector<BytecodeCase> Cases;
    for (unsigned Observed = 1; Observed <= 3; ++Observed)
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        auto Three = Builder.addConstantString({"3", 1});
        auto One = Builder.addConstantString({"1", 1});
        Builder.emitABC(LOP_LOADNIL, 0, 0, 0);
        Builder.emitAD(LOP_LOADK, 1, Three);
        Builder.emitAD(LOP_LOADK, 2, One);
        Builder.emitAD(LOP_LOADK, 3, One);
        auto Prepare = Builder.emitLabel();
        Builder.emitAD(LOP_FORNPREP, 1, 0);
        auto Body = Builder.emitLabel();
        Builder.emitABC(LOP_MOVE, 0, std::uint8_t(Observed), 0);
        auto Tail = Builder.emitLabel();
        Builder.emitAD(LOP_FORNLOOP, 1, 0);
        auto Exit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        PatchJump(Builder, Prepare, Exit);
        PatchJump(Builder, Tail, Body);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_numeric_coercion_read_" + std::to_string(Observed), Builder.getBytecode(),
                         Observed == 2 ? "3:1:1;" : "3:1:3;"});
    }
    for (unsigned Observed = 1; Observed <= 3; ++Observed)
    {
        Luau::BytecodeBuilder Builder;
        auto Main = Builder.beginFunction(0);
        auto Three = Builder.addConstantString({"3", 1});
        auto One = Builder.addConstantString({"1", 1});
        Builder.emitABC(LOP_LOADB, 0, 1, 0);
        Builder.emitAD(LOP_LOADK, 1, Three);
        Builder.emitAD(LOP_LOADK, 2, One);
        Builder.emitAD(LOP_LOADK, 3, One);
        auto Prepare = Builder.emitLabel();
        Builder.emitAD(LOP_FORNPREP, 1, 0);
        auto Body = Builder.emitLabel();
        Builder.emitAD(LOP_JUMPIF, 0, 0);
        auto Tail = Builder.emitLabel();
        Builder.emitAD(LOP_FORNLOOP, 1, 0);
        auto Exit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, 0, 2, 0);
        auto OtherExit = Builder.emitLabel();
        Builder.emitABC(LOP_RETURN, std::uint8_t(Observed), 2, 0);
        PatchJump(Builder, Prepare, Exit);
        PatchJump(Builder, Tail, Body);
        PatchJump(Builder, Body, OtherExit);
        Builder.endFunction(4, 0);
        FinishBytecode(Builder, Main);
        Cases.push_back({"bytecode_numeric_coercion_exit_" + std::to_string(Observed), Builder.getBytecode(),
                         Observed == 1 ? "3:1:3;" : "3:1:1;"});
    }
    return Cases;
}
}
