#pragma once

#include "Astra/Decompiler.hpp"
#include "Bytecode.hpp"
#include "Luau/Common.h"

#include <string>

#if LUAU_HAS_CALL_FEEDBACK_FLAG
LUAU_FASTFLAG(LuauEmitCallFeedback)
#endif

namespace Astra::Tests
{
class CallFeedbackScope
{
public:
    CallFeedbackScope()
    {
#if LUAU_HAS_CALL_FEEDBACK_FLAG
        FFlag::LuauEmitCallFeedback.value = true;
#endif
    }

    ~CallFeedbackScope()
    {
#if LUAU_HAS_CALL_FEEDBACK_FLAG
        FFlag::LuauEmitCallFeedback.value = false;
#endif
    }

    CallFeedbackScope(const CallFeedbackScope &) = delete;
    CallFeedbackScope &operator=(const CallFeedbackScope &) = delete;
};

inline std::string EncodeForRoblox(std::string Bytes)
{
    Options Settings;
    Settings.Encoding = OpcodeEncoding::Plain;
    const Chunk Parsed = ReadBytecode(Bytes, Settings);
    auto Encode = [&](const Prototype &Proto, std::size_t Pc)
    {
        char &Opcode = Bytes[Proto.CodeOffset + Pc * 4];
        Opcode = char(static_cast<unsigned char>(Opcode) * 227);
    };

    for (const auto &Proto : Parsed.Prototypes)
        for (const auto &Instr : Proto.Instructions)
        {
            Encode(Proto, Instr.Pc);
            for (std::size_t Pc = Instr.NextPc - Instr.Captures.size(); Pc < Instr.NextPc; ++Pc)
                Encode(Proto, Pc);
        }
    return Bytes;
}
}
