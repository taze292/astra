#include "Opcodes.hpp"

#include <iterator>

namespace Astra
{
namespace
{
constexpr unsigned WritesA = 1 << 0;
constexpr unsigned HasAux = 1 << 1;
constexpr unsigned Jumps = 1 << 2;
constexpr unsigned FastCall = 1 << 3;

constexpr std::uint32_t A = 0x0000ff00;
constexpr std::uint32_t B = 0x00ff0000;
constexpr std::uint32_t C = 0xff000000;
constexpr std::uint32_t D = 0xffff0000;

// The table of all opcodes

struct OpcodeInfo
{
    const char *Name;
    unsigned Facts;
    std::uint32_t UsedBits;
    unsigned FirstVersion;
};

constexpr OpcodeInfo OpcodeTable[] = {
    {"NOP", 0, 0, 1},
    {"BREAK", 0, 0, 1},
    {"LOADNIL", WritesA, A, 1},
    {"LOADB", WritesA, A | B | C, 1},
    {"LOADN", WritesA, A | D, 1},
    {"LOADK", WritesA, A | D, 1},
    {"MOVE", WritesA, A | B, 1},
    {"GETGLOBAL", WritesA | HasAux, A | C, 1},
    {"SETGLOBAL", HasAux, A | C, 1},
    {"GETUPVAL", WritesA, A | B, 1},
    {"SETUPVAL", 0, A | B, 1},
    {"CLOSEUPVALS", 0, A, 1},
    {"GETIMPORT", WritesA | HasAux, A | D, 1},
    {"GETTABLE", WritesA, A | B | C, 1},
    {"SETTABLE", 0, A | B | C, 1},
    {"GETTABLEKS", WritesA | HasAux, A | B | C, 1},
    {"SETTABLEKS", HasAux, A | B | C, 1},
    {"GETTABLEN", WritesA, A | B | C, 1},
    {"SETTABLEN", 0, A | B | C, 1},
    {"NEWCLOSURE", WritesA, A | D, 1},
    {"NAMECALL", HasAux, A | B | C, 1},
    {"CALL", 0, A | B | C, 1},
    {"RETURN", 0, A | B, 1},
    {"JUMP", Jumps, D, 1},
    {"JUMPBACK", Jumps, D, 1},
    {"JUMPIF", Jumps, A | D, 1},
    {"JUMPIFNOT", Jumps, A | D, 1},
    {"JUMPIFEQ", HasAux | Jumps, A | D, 1},
    {"JUMPIFLE", HasAux | Jumps, A | D, 1},
    {"JUMPIFLT", HasAux | Jumps, A | D, 1},
    {"JUMPIFNOTEQ", HasAux | Jumps, A | D, 1},
    {"JUMPIFNOTLE", HasAux | Jumps, A | D, 1},
    {"JUMPIFNOTLT", HasAux | Jumps, A | D, 1},
    {"ADD", WritesA, A | B | C, 1},
    {"SUB", WritesA, A | B | C, 1},
    {"MUL", WritesA, A | B | C, 1},
    {"DIV", WritesA, A | B | C, 1},
    {"MOD", WritesA, A | B | C, 1},
    {"POW", WritesA, A | B | C, 1},
    {"ADDK", WritesA, A | B | C, 1},
    {"SUBK", WritesA, A | B | C, 1},
    {"MULK", WritesA, A | B | C, 1},
    {"DIVK", WritesA, A | B | C, 1},
    {"MODK", WritesA, A | B | C, 1},
    {"POWK", WritesA, A | B | C, 1},
    {"AND", WritesA, A | B | C, 1},
    {"OR", WritesA, A | B | C, 1},
    {"ANDK", WritesA, A | B | C, 1},
    {"ORK", WritesA, A | B | C, 1},
    {"CONCAT", WritesA, A | B | C, 1},
    {"NOT", WritesA, A | B, 1},
    {"MINUS", WritesA, A | B, 1},
    {"LENGTH", WritesA, A | B, 1},
    {"NEWTABLE", WritesA | HasAux, A | B, 1},
    {"DUPTABLE", WritesA, A | D, 1},
    {"SETLIST", HasAux, A | B | C, 1},
    {"FORNPREP", Jumps, A | D, 1},
    {"FORNLOOP", Jumps, A | D, 1},
    {"FORGLOOP", HasAux | Jumps, A | D, 1},
    {"FORGPREP_INEXT", Jumps, A | D, 1},
    {"FASTCALL3", HasAux | FastCall, A | B | C, 6},
    {"FORGPREP_NEXT", Jumps, A | D, 1},
    {"NATIVECALL", 0, 0, 1},
    {"GETVARARGS", 0, A | B, 1},
    {"DUPCLOSURE", WritesA, A | D, 1},
    {"PREPVARARGS", 0, A, 1},
    {"LOADKX", WritesA | HasAux, A, 1},
    {"JUMPX", 0, A | D, 1},
    {"FASTCALL", FastCall, A | C, 1},
    {"COVERAGE", 0, 0, 1},
    {"CAPTURE", 0, A | B, 1},
    {"SUBRK", WritesA, A | B | C, 5},
    {"DIVRK", WritesA, A | B | C, 5},
    {"FASTCALL1", FastCall, A | B | C, 1},
    {"FASTCALL2", HasAux | FastCall, A | B | C, 1},
    {"FASTCALL2K", HasAux | FastCall, A | B | C, 1},
    {"FORGPREP", Jumps, A | D, 1},
    {"JUMPXEQKNIL", HasAux | Jumps, A | D, 1},
    {"JUMPXEQKB", HasAux | Jumps, A | D, 1},
    {"JUMPXEQKN", HasAux | Jumps, A | D, 1},
    {"JUMPXEQKS", HasAux | Jumps, A | D, 1},
    {"IDIV", WritesA, A | B | C, 4},
    {"IDIVK", WritesA, A | B | C, 4},
    {"GETUDATAKS", WritesA | HasAux, A | B | C, 9},
    {"SETUDATAKS", HasAux, A | B | C, 9},
    {"NAMECALLUDATA", HasAux, A | B | C, 9},
    {"NEWCLASSMEMBER", HasAux, A | B | C, 10},
    {"CALLFB", HasAux, A | B | C, 11},
    {"CMPPROTO", HasAux | Jumps, A | D, 11},
    {"FASTPCALL", FastCall, A | B | C, 14},
    {"NEWCLASS", WritesA | HasAux, A | B | C, 100},
    {"CONSTRUCT", WritesA | HasAux, A | B, 100},
    {"FINCONSTRUCT", FastCall, A | C, 100},
    {"GETPRIVATEFIELD", WritesA | HasAux, A | B | C, 100},
    {"SETPRIVATEFIELD", HasAux, A | B | C, 100},
};
static_assert(std::size(OpcodeTable) == OpcodeCount, "OpcodeTable needs one row for every Opcode");

// Questions about an opcode

bool HasFact(Opcode Op, unsigned Fact)
{
    return (OpcodeTable[unsigned(Op)].Facts & Fact) != 0;
}
}

std::string OpcodeName(Opcode Op)
{
    return OpcodeTable[unsigned(Op)].Name;
}

unsigned InstructionWords(Opcode Op)
{
    return HasFact(Op, HasAux) ? 2 : 1;
}

std::uint32_t UsedOperandBits(Opcode Op)
{
    return OpcodeTable[unsigned(Op)].UsedBits | 255;
}

std::uint32_t UsedAuxBits(Opcode Op)
{
    constexpr std::uint32_t HighBit = 0x80000000u;
    switch (Op)
    {
    case Opcode::JumpCompareNil:
        return HighBit;
    case Opcode::JumpCompareBoolean:
        return HighBit | 1;
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return HighBit | 0xffffff;
    case Opcode::GenericForLoop:
        return HighBit | 255;
    case Opcode::FastCall3:
        return 0xffff;
    default:
        return ~0u;
    }
}

std::uint32_t UsedImportBits(std::uint32_t Path)
{
    const unsigned NameCount = Path >> 30;
    return NameCount < 3 ? ~(~0u >> (2 + 10 * NameCount)) : ~0u;
}

unsigned FirstVersion(Opcode Op)
{
    return OpcodeTable[unsigned(Op)].FirstVersion;
}

bool WritesRegisterA(Opcode Op)
{
    return HasFact(Op, WritesA);
}

bool HasJumpOffset(Opcode Op)
{
    return HasFact(Op, Jumps);
}

bool IsFastCall(Opcode Op)
{
    return HasFact(Op, FastCall);
}

bool IsJump(Opcode Op)
{
    return Op == Opcode::Jump || Op == Opcode::JumpBack || Op == Opcode::JumpExtended;
}

bool IsConditionalJump(Opcode Op)
{
    return (Op >= Opcode::JumpIf && Op <= Opcode::JumpIfNotLess) ||
           (Op >= Opcode::JumpCompareNil && Op <= Opcode::JumpCompareString);
}

bool IsCall(Opcode Op)
{
    return Op == Opcode::Call || Op == Opcode::CallFeedback;
}

bool IsGenericForPrepare(Opcode Op)
{
    return Op == Opcode::GenericForPrepare || Op == Opcode::GenericForPrepareNext ||
           Op == Opcode::GenericForPrepareInext;
}

bool FallsThrough(Opcode Op)
{
    return !IsJump(Op) && !IsGenericForPrepare(Op) && Op != Opcode::Return;
}

bool IsLoopInstruction(Opcode Op)
{
    return Op == Opcode::NumericForPrepare || Op == Opcode::NumericForLoop || Op == Opcode::GenericForLoop ||
           IsGenericForPrepare(Op);
}
}
