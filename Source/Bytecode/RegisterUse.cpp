#include "RegisterUse.hpp"

#include <algorithm>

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
    auto Range = [&](unsigned First, unsigned End)
    {
        const auto Registers = MakeRange(First, std::min(End, Proto.StackSize));
        return std::vector<unsigned>(Registers.begin(), Registers.end());
    };

    switch (Instr.Op)
    {
    case Opcode::Move:
    case Opcode::GetTableString:
    case Opcode::GetUserdataString:
    case Opcode::GetTableNumber:
    case Opcode::Not:
    case Opcode::Negate:
    case Opcode::Length:
    case Opcode::NameCall:
    case Opcode::NameCallUserdata:
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::DivideConstant:
    case Opcode::ModuloConstant:
    case Opcode::PowerConstant:
    case Opcode::AndConstant:
    case Opcode::OrConstant:
    case Opcode::FloorDivideConstant:
    case Opcode::Construct:
    case Opcode::GetPrivateField:
        return {Instr.B};

    case Opcode::SetGlobal:
    case Opcode::SetUpvalue:
    case Opcode::JumpIf:
    case Opcode::JumpIfNot:
    case Opcode::JumpCompareNil:
    case Opcode::JumpCompareBoolean:
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
    case Opcode::ComparePrototype:
    case Opcode::FinishConstruct:
        return {Instr.A};

    case Opcode::ConstantSubtract:
    case Opcode::ConstantDivide:
        return {Instr.C};

    case Opcode::GetTable:
    case Opcode::Add:
    case Opcode::Subtract:
    case Opcode::Multiply:
    case Opcode::Divide:
    case Opcode::Modulo:
    case Opcode::Power:
    case Opcode::And:
    case Opcode::Or:
    case Opcode::FloorDivide:
        return {Instr.B, Instr.C};

    case Opcode::SetTable:
        return {Instr.A, Instr.B, Instr.C};

    case Opcode::SetTableString:
    case Opcode::SetUserdataString:
    case Opcode::SetTableNumber:
    case Opcode::SetPrivateField:
        return {Instr.A, Instr.B};

    case Opcode::NewClassMember:
        return {Instr.A, Instr.C};

    case Opcode::JumpIfEqual:
    case Opcode::JumpIfLessEqual:
    case Opcode::JumpIfLess:
    case Opcode::JumpIfNotEqual:
    case Opcode::JumpIfNotLessEqual:
    case Opcode::JumpIfNotLess:
        return {Instr.A, Instr.Aux};

    case Opcode::Concat:
        return Range(Instr.B, Instr.C + 1);

    case Opcode::Call:
    case Opcode::CallFeedback:
        return Range(Instr.A, Instr.B ? Instr.A + Instr.B : Proto.StackSize);

    case Opcode::Return:
        return Range(Instr.A, Instr.B ? Instr.A + Instr.B - 1 : Proto.StackSize);

    case Opcode::SetList:
    {
        auto Result = Range(Instr.B, Instr.C ? Instr.B + Instr.C - 1 : Proto.StackSize);
        Result.insert(Result.begin(), Instr.A);
        return Result;
    }

    case Opcode::NumericForPrepare:
    case Opcode::NumericForLoop:
    case Opcode::GenericForPrepare:
    case Opcode::GenericForPrepareNext:
    case Opcode::GenericForPrepareInext:
    case Opcode::GenericForLoop:
        return Range(Instr.A, Instr.A + 3);

    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
    {
        std::vector<unsigned> Result;
        for (const auto &Captured : Instr.Captures)
        {
            bool CapturesItself = Captured.Kind == CaptureKind::Value && Captured.Index == Instr.A;
            if (Captured.Kind != CaptureKind::Upvalue && !CapturesItself)
                Result.push_back(Captured.Index);
        }
        return Result;
    }

    case Opcode::CloseUpvalues:
        return Range(Instr.A, Proto.StackSize);

    case Opcode::NewClass:
        if (Instr.B != 255)
            return {Instr.B};
        return {};

    default:
        return {};
    }
}

// Registers that an instruction writes

RegisterRange WrittenRegisters(const Instruction &Instr, const Prototype &Proto)
{
    switch (Instr.Op)
    {
    case Opcode::NameCall:
    case Opcode::NameCallUserdata:
        return MakeRange(Instr.A, Instr.A + 2);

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
