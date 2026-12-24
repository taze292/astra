#pragma once

#include "Luau/BytecodeBuilder.h"

#include <cstddef>
#include <stdexcept>
#include <string>

namespace Astra::Tests
{
struct SourceCase
{
    std::string Name;
    std::string Source;
};

struct BytecodeCase
{
    std::string Name;
    std::string Bytecode;
    std::string Expected;
};

inline void PatchJump(Luau::BytecodeBuilder &Builder, std::size_t From, std::size_t To)
{
    if (!Builder.patchJumpD(From, To))
        throw std::runtime_error("A jump in a test case is too long");
}

inline void FinishBytecode(Luau::BytecodeBuilder &Builder, unsigned MainFunction)
{
    Builder.setMainFunction(MainFunction);
    Builder.finalize();
}

inline unsigned AddCountingIterator(Luau::BytecodeBuilder &Builder)
{
    unsigned Iterator = Builder.beginFunction(2);
    auto One = Builder.addConstantNumber(1);
    Builder.emitAD(LOP_LOADN, 2, 3);
    auto Test = Builder.emitLabel();
    Builder.emitAD(LOP_JUMPIFNOTLT, 1, 0);
    Builder.emitAux(2);
    Builder.emitABC(LOP_ADDK, 0, 1, std::uint8_t(One));
    Builder.emitABC(LOP_RETURN, 0, 2, 0);
    auto Finished = Builder.emitLabel();
    Builder.emitABC(LOP_LOADNIL, 0, 0, 0);
    Builder.emitABC(LOP_RETURN, 0, 2, 0);
    PatchJump(Builder, Test, Finished);
    Builder.endFunction(3, 0);
    return Iterator;
}
}
