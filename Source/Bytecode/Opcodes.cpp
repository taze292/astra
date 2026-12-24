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

// The table of all opcodes

struct OpcodeInfo
{
    const char *Name;
    unsigned Facts;
};

constexpr OpcodeInfo OpcodeTable[] = {
    {"NOP", 0},
    {"BREAK", 0},
    {"LOADNIL", WritesA},
    {"LOADB", WritesA},
    {"LOADN", WritesA},
    {"LOADK", WritesA},
    {"MOVE", WritesA},
    {"GETGLOBAL", WritesA | HasAux},
    {"SETGLOBAL", HasAux},
    {"GETUPVAL", WritesA},
    {"SETUPVAL", 0},
    {"CLOSEUPVALS", 0},
    {"GETIMPORT", WritesA | HasAux},
    {"GETTABLE", WritesA},
    {"SETTABLE", 0},
    {"GETTABLEKS", WritesA | HasAux},
    {"SETTABLEKS", HasAux},
    {"GETTABLEN", WritesA},
    {"SETTABLEN", 0},
    {"NEWCLOSURE", WritesA},
    {"NAMECALL", HasAux},
    {"CALL", 0},
    {"RETURN", 0},
    {"JUMP", Jumps},
    {"JUMPBACK", Jumps},
    {"JUMPIF", Jumps},
    {"JUMPIFNOT", Jumps},
    {"JUMPIFEQ", HasAux | Jumps},
    {"JUMPIFLE", HasAux | Jumps},
    {"JUMPIFLT", HasAux | Jumps},
    {"JUMPIFNOTEQ", HasAux | Jumps},
    {"JUMPIFNOTLE", HasAux | Jumps},
    {"JUMPIFNOTLT", HasAux | Jumps},
    {"ADD", WritesA},
    {"SUB", WritesA},
    {"MUL", WritesA},
    {"DIV", WritesA},
    {"MOD", WritesA},
    {"POW", WritesA},
    {"ADDK", WritesA},
    {"SUBK", WritesA},
    {"MULK", WritesA},
    {"DIVK", WritesA},
    {"MODK", WritesA},
    {"POWK", WritesA},
    {"AND", WritesA},
    {"OR", WritesA},
    {"ANDK", WritesA},
    {"ORK", WritesA},
    {"CONCAT", WritesA},
    {"NOT", WritesA},
    {"MINUS", WritesA},
    {"LENGTH", WritesA},
    {"NEWTABLE", WritesA | HasAux},
    {"DUPTABLE", WritesA},
    {"SETLIST", HasAux},
    {"FORNPREP", Jumps},
    {"FORNLOOP", Jumps},
    {"FORGLOOP", HasAux | Jumps},
    {"FORGPREP_INEXT", Jumps},
    {"FASTCALL3", HasAux | FastCall},
    {"FORGPREP_NEXT", Jumps},
    {"NATIVECALL", 0},
    {"GETVARARGS", 0},
    {"DUPCLOSURE", WritesA},
    {"PREPVARARGS", 0},
    {"LOADKX", WritesA | HasAux},
    {"JUMPX", 0},
    {"FASTCALL", FastCall},
    {"COVERAGE", 0},
    {"CAPTURE", 0},
    {"SUBRK", WritesA},
    {"DIVRK", WritesA},
    {"FASTCALL1", FastCall},
    {"FASTCALL2", HasAux | FastCall},
    {"FASTCALL2K", HasAux | FastCall},
    {"FORGPREP", Jumps},
    {"JUMPXEQKNIL", HasAux | Jumps},
    {"JUMPXEQKB", HasAux | Jumps},
    {"JUMPXEQKN", HasAux | Jumps},
    {"JUMPXEQKS", HasAux | Jumps},
    {"IDIV", WritesA},
    {"IDIVK", WritesA},
    {"GETUDATAKS", WritesA | HasAux},
    {"SETUDATAKS", HasAux},
    {"NAMECALLUDATA", HasAux},
    {"NEWCLASSMEMBER", HasAux},
    {"CALLFB", HasAux},
    {"CMPPROTO", HasAux | Jumps},
    {"FASTPCALL", FastCall},
    {"NEWCLASS", WritesA | HasAux},
    {"CONSTRUCT", WritesA | HasAux},
    {"FINCONSTRUCT", FastCall},
    {"GETPRIVATEFIELD", WritesA | HasAux},
    {"SETPRIVATEFIELD", HasAux},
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

bool IsMethodLookup(Opcode Op)
{
    return Op == Opcode::NameCall || Op == Opcode::NameCallUserdata;
}

bool IsGenericForPrepare(Opcode Op)
{
    return Op == Opcode::GenericForPrepare || Op == Opcode::GenericForPrepareNext ||
           Op == Opcode::GenericForPrepareInext;
}

bool IsLoopInstruction(Opcode Op)
{
    return Op == Opcode::NumericForPrepare || Op == Opcode::NumericForLoop || Op == Opcode::GenericForLoop ||
           IsGenericForPrepare(Op);
}
}
