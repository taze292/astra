#include "LoopJumps.hpp"

namespace Astra
{
namespace
{
constexpr unsigned MaxJumpSteps = 64;

bool LeadsTo(const Prototype &Proto, unsigned Pc, int Target)
{
    for (unsigned Step = 0; Step < MaxJumpSteps; ++Step)
    {
        if (int(Pc) == Target)
            return true;
        const auto &Instr = Proto.Instructions[unsigned(Proto.InstructionAt(Pc))];
        if (!IsJump(Instr.Op))
            return false;
        Pc = unsigned(Instr.JumpTarget());
    }
    return false;
}

Instruction *FindLoopEnd(Prototype &Proto, std::size_t PrepareNode)
{
    const auto &Prepare = Proto.Instructions[PrepareNode];
    if (IsGenericForPrepare(Prepare.Op))
    {
        auto &Tail = Proto.Instructions[unsigned(Proto.InstructionAt(unsigned(Prepare.JumpTarget())))];
        return Tail.Op == Opcode::GenericForLoop && Tail.A == Prepare.A ? &Tail : nullptr;
    }
    for (std::size_t Node = PrepareNode + 1; Node < Proto.Instructions.size(); ++Node)
    {
        auto &Tail = Proto.Instructions[Node];
        if (Tail.Op == Opcode::NumericForLoop && Tail.A == Prepare.A)
            return &Tail;
    }
    return nullptr;
}
}

void RestoreLoopJumps(Chunk &Parsed)
{
    for (auto &Proto : Parsed.Prototypes)
        for (std::size_t Node = 0; Node + 1 < Proto.Instructions.size(); ++Node)
        {
            const auto &Prepare = Proto.Instructions[Node];
            bool IsLoop = Prepare.Op == Opcode::NumericForPrepare || IsGenericForPrepare(Prepare.Op);
            if (!IsLoop || !IsJump(Proto.Instructions[Node + 1].Op))
                continue;
            Instruction *Tail = FindLoopEnd(Proto, Node);
            if (Tail && Tail->Pc >= Prepare.NextPc && LeadsTo(Proto, Prepare.NextPc, Tail->JumpTarget()))
                Tail->D = int(Prepare.NextPc) - int(Tail->Pc) - 1;
        }
}
}
