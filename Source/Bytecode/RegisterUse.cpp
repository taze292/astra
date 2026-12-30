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

RegisterRange WrittenRegisters(const Instruction &Instr, const Prototype &Proto)
{
    if (IsMethodLookup(Instr))
        return MakeRange(Instr.A, Instr.A + 2);

    switch (Instr.Op)
    {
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

bool IsMethodLookup(const Instruction &Instr)
{
    return Instr.Op == Opcode::NameCall || Instr.Op == Opcode::NameCallUserdata ||
           (Instr.Op == Opcode::GetPrivateField && Instr.AccessedMember().IsCalled);
}

bool UsesFirstParameterAsObject(const Prototype &Proto)
{
    return Proto.UsesFirstParameter ||
           std::ranges::any_of(Proto.Instructions,
                               [](const Instruction &Instr)
                               {
                                   return Instr.B == 0 &&
                                          (Instr.Op == Opcode::NameCall || Instr.Op == Opcode::SetTableString ||
                                           Instr.Op == Opcode::GetTableString || Instr.Op == Opcode::GetPrivateField ||
                                           Instr.Op == Opcode::SetPrivateField);
                               });
}
}
