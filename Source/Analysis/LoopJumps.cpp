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

bool IsSameExit(const Prototype &Proto, unsigned Pc, unsigned Target)
{
    if (Pc >= Proto.Code.size())
        return false;
    const auto &Left = Proto.Instructions[unsigned(Proto.InstructionAt(Pc))];
    const auto &Right = Proto.Instructions[unsigned(Proto.InstructionAt(Target))];
    return LeadsTo(Proto, Pc, int(Target)) ||
           (Left.Op == Opcode::Return && Right.Op == Opcode::Return && Left.A == Right.A && Left.B == Right.B);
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
            auto &Prepare = Proto.Instructions[Node];
            const bool IsLoop = Prepare.Op == Opcode::NumericForPrepare || IsGenericForPrepare(Prepare.Op);
            if (!IsLoop)
                continue;
            Instruction *Tail = FindLoopEnd(Proto, Node);
            if (!Tail || Tail->Pc < Prepare.NextPc)
                continue;
            if (Prepare.Op == Opcode::NumericForPrepare &&
                IsSameExit(Proto, Tail->NextPc, unsigned(Prepare.JumpTarget())))
                Prepare.D = int(Tail->NextPc) - int(Prepare.Pc) - 1;
            if (IsJump(Proto.Instructions[Node + 1].Op) && LeadsTo(Proto, Prepare.NextPc, Tail->JumpTarget()))
                Tail->D = int(Prepare.NextPc) - int(Tail->Pc) - 1;
        }
}
}
