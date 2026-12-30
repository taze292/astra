#include "RegisterUse.hpp"

namespace Astra
{
namespace
{
RegisterRange MakeRange(unsigned First, unsigned End)
{
    return RegisterRange(First, std::max(First, End));
}
}

// Registers that an instruction reads

std::vector<unsigned> ReadRegisters(const Instruction &Instr, const Prototype &Proto)
{
    std::vector<unsigned> Registers;
    ForEachReadRegister(Instr, Proto.StackSize, [&](unsigned Register) { Registers.push_back(Register); });
    return Registers;
}

// Registers that an instruction writes

bool LooksUpMethod(const Instruction &Instr)
{
    constexpr unsigned IsMethodBit = 512;
    return IsMethodLookup(Instr.Op) || (Instr.Op == Opcode::GetPrivateField && (Instr.Aux & IsMethodBit));
}

RegisterRange WrittenRegisters(const Instruction &Instr, const Prototype &Proto)
{
    switch (Instr.Op)
    {
    case Opcode::NameCall:
    case Opcode::NameCallUserdata:
        return MakeRange(Instr.A, Instr.A + 2);

    case Opcode::GetPrivateField:
        return MakeRange(Instr.A, Instr.A + (LooksUpMethod(Instr) ? 2 : 1));

    case Opcode::Call:
    case Opcode::CallFeedback:
        return MakeRange(Instr.A, Instr.C ? Instr.A + Instr.C - 1 : Proto.StackSize);

    case Opcode::GetVarargs:
        return MakeRange(Instr.A, Instr.B ? Instr.A + Instr.B - 1 : Proto.StackSize);

    case Opcode::NumericForPrepare:
    case Opcode::NumericForLoop:
        return MakeRange(Instr.A + 2, Instr.A + 3);

    case Opcode::GenericForLoop:
    {
        unsigned VariableCount = Instr.Aux & 255;
        return MakeRange(Instr.A + 2, Instr.A + 3 + VariableCount);
    }

    default:
        if (WritesRegisterA(Instr.Op))
            return MakeRange(Instr.A, Instr.A + 1);
        return MakeRange(0, 0);
    }
}
}
