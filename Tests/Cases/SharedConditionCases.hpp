#pragma once

#include "TestCase.hpp"

#include "Luau/BytecodeBuilder.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Astra::Tests
{
inline std::vector<BytecodeCase> SharedConditionCases()
{
    std::vector<BytecodeCase> Cases;
    std::uint32_t Seed = 0x5791b;
    auto Random = [&]()
    {
        return Seed = Seed * 1664525u + 1013904223u;
    };
    for (unsigned Graph = 0; Graph < 12; ++Graph)
    {
        unsigned Count = 4 + Graph % 4;
        std::vector<unsigned> Taken;
        for (unsigned Index = 0; Index < Count; ++Index)
            Taken.push_back(Index + 1 + Random() % (Count + 1 - Index));
        Taken[0] = 2;
        Taken[Count - 1] = Count + 1;
        unsigned All = (1u << Count) - 1;
        std::vector<unsigned> Masks{0, All, Random() & All, Random() & All};
        for (unsigned Variant = 0; Variant < Masks.size(); ++Variant)
        {
            unsigned Mask = Masks[Variant], Destination = 0;
            std::uint64_t Trace = 0;
            while (Destination < Count)
            {
                Trace = Trace * 11 + Destination + 1;
                Destination = Mask & (1u << Destination) ? Taken[Destination] : Destination + 1;
            }
            Luau::BytecodeBuilder Builder;
            auto Equal = Builder.beginFunction(2);
            auto Id = Builder.addConstantString({"id", 2});
            auto Flag = Builder.addConstantString({"flag", 4});
            auto Eleven = Builder.addConstantNumber(11);
            Builder.emitABC(LOP_GETUPVAL, 2, 0, 0);
            Builder.emitABC(LOP_MULK, 2, 2, std::uint8_t(Eleven));
            Builder.emitABC(LOP_GETTABLEKS, 3, 0, 0);
            Builder.emitAux(unsigned(Id));
            Builder.emitABC(LOP_ADD, 2, 2, 3);
            Builder.emitABC(LOP_SETUPVAL, 2, 0, 0);
            Builder.emitABC(LOP_GETTABLEKS, 0, 0, 0);
            Builder.emitAux(unsigned(Flag));
            Builder.emitABC(LOP_RETURN, 0, 2, 0);
            Builder.endFunction(4, 1);

            auto Main = Builder.beginFunction(0);
            auto EqKey = Builder.addConstantString({"__eq", 4});
            auto IdKey = Builder.addConstantString({"id", 2});
            auto FlagKey = Builder.addConstantString({"flag", 4});
            auto SetMetatable = Builder.addConstantString({"setmetatable", 12});
            auto Scratch = std::uint8_t(Count + 3);
            auto Table = [&](std::uint8_t Register)
            {
                Builder.emitABC(LOP_NEWTABLE, Register, 0, 0);
                Builder.emitAux(0);
            };
            auto SetMeta = [&](std::uint8_t Register)
            {
                Builder.emitABC(LOP_GETGLOBAL, Scratch, 0, 0);
                Builder.emitAux(unsigned(SetMetatable));
                Builder.emitABC(LOP_MOVE, Scratch + 1, Register, 0);
                Builder.emitABC(LOP_MOVE, Scratch + 2, 1, 0);
                Builder.emitABC(LOP_CALL, Scratch, 3, 1);
            };
            Builder.emitAD(LOP_LOADN, 0, 0);
            Table(1);
            Builder.emitAD(LOP_NEWCLOSURE, Scratch, Builder.addChildFunction(Equal));
            Builder.emitABC(LOP_CAPTURE, LCT_REF, 0, 0);
            Builder.emitABC(LOP_SETTABLEKS, Scratch, 1, 0);
            Builder.emitAux(unsigned(EqKey));
            Table(2);
            SetMeta(2);
            for (unsigned Index = 0; Index < Count; ++Index)
            {
                auto Object = std::uint8_t(Index + 3);
                Table(Object);
                Builder.emitAD(LOP_LOADN, Scratch, std::int16_t(Index + 1));
                Builder.emitABC(LOP_SETTABLEKS, Scratch, Object, 0);
                Builder.emitAux(unsigned(IdKey));
                Builder.emitABC(LOP_LOADB, Scratch, (Mask >> Index) & 1, 0);
                Builder.emitABC(LOP_SETTABLEKS, Scratch, Object, 0);
                Builder.emitAux(unsigned(FlagKey));
                SetMeta(Object);
            }
            std::vector<std::size_t> Labels;
            for (unsigned Index = 0; Index < Count; ++Index)
            {
                Labels.push_back(Builder.emitLabel());
                Builder.emitAD(LOP_JUMPIFEQ, std::uint8_t(Index + 3), 0);
                Builder.emitAux(2);
            }
            Labels.push_back(Builder.emitLabel());
            Builder.emitABC(LOP_LOADB, 1, 0, 0);
            auto JoinFalse = Builder.emitLabel();
            Builder.emitAD(LOP_JUMP, 0, 0);
            Labels.push_back(Builder.emitLabel());
            Builder.emitABC(LOP_LOADB, 1, 1, 0);
            auto Join = Builder.emitLabel();
            Builder.emitABC(LOP_CLOSEUPVALS, 0, 0, 0);
            Builder.emitABC(LOP_RETURN, 0, 3, 0);
            for (unsigned Index = 0; Index < Count; ++Index)
                PatchJump(Builder, Labels[Index], Labels[Taken[Index]]);
            PatchJump(Builder, JoinFalse, Join);
            Builder.endFunction(Scratch + 3, 0);
            FinishBytecode(Builder, Main);
            std::string Value = std::to_string(Trace);
            Cases.push_back({"bytecode_predicate_dag_" + std::to_string(Graph) + "_" + std::to_string(Variant),
                             Builder.getBytecode(),
                             "3:" + std::to_string(Value.size()) + ":" + Value +
                                 (Destination == Count ? ";1:false;" : ";1:true;")});
        }
    }
    return Cases;
}
}
