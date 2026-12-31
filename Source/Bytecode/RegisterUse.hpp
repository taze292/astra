#pragma once

#include "Bytecode.hpp"

#include <algorithm>
#include <cstddef>
#include <ranges>

namespace Astra
{
using RegisterRange = std::ranges::iota_view<unsigned, unsigned>;

class RegisterList
{
public:
    void Add(unsigned Register)
    {
        if (Count < Capacity)
            Items[Count++] = Register;
    }

    const unsigned *begin() const
    {
        return Items;
    }

    const unsigned *end() const
    {
        return Items + Count;
    }

    std::size_t size() const
    {
        return Count;
    }

private:
    static constexpr std::size_t Capacity = 512;

    std::size_t Count = 0;
    unsigned Items[Capacity];
};

RegisterList ReadRegisters(const Instruction &Instr, const Prototype &Proto);
bool IsMethodLookup(const Instruction &Instr);
bool UsesFirstParameterAsObject(const Prototype &Proto);
RegisterRange WrittenRegisters(const Instruction &Instr, const Prototype &Proto);

template <typename Function> void ForEachReadRegister(const Instruction &Instr, unsigned StackEnd, Function Action)
{
    auto Visit = [&](auto... Registers)
    {
        (Action(Registers), ...);
    };
    auto VisitRange = [&](unsigned First, unsigned End)
    {
        for (unsigned Register = First; Register < std::min(End, StackEnd); ++Register)
            Action(Register);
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
        Visit(Instr.B);
        return;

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
        Visit(Instr.A);
        return;

    case Opcode::ConstantSubtract:
    case Opcode::ConstantDivide:
        Visit(Instr.C);
        return;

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
        Visit(Instr.B, Instr.C);
        return;

    case Opcode::SetTable:
        Visit(Instr.A, Instr.B, Instr.C);
        return;

    case Opcode::SetTableString:
    case Opcode::SetUserdataString:
    case Opcode::SetTableNumber:
    case Opcode::SetPrivateField:
        Visit(Instr.A, Instr.B);
        return;

    case Opcode::NewClassMember:
        Visit(Instr.A, Instr.C);
        return;

    case Opcode::JumpIfEqual:
    case Opcode::JumpIfLessEqual:
    case Opcode::JumpIfLess:
    case Opcode::JumpIfNotEqual:
    case Opcode::JumpIfNotLessEqual:
    case Opcode::JumpIfNotLess:
        Visit(Instr.A, Instr.Aux);
        return;

    case Opcode::Concat:
        VisitRange(Instr.B, Instr.C + 1);
        return;

    case Opcode::Call:
    case Opcode::CallFeedback:
        VisitRange(Instr.A, Instr.B ? Instr.A + Instr.B : StackEnd);
        return;

    case Opcode::Return:
        VisitRange(Instr.A, Instr.B ? Instr.A + Instr.B - 1 : StackEnd);
        return;

    case Opcode::SetList:
        Visit(Instr.A);
        VisitRange(Instr.B, Instr.C ? Instr.B + Instr.C - 1 : StackEnd);
        return;

    case Opcode::NumericForPrepare:
    case Opcode::NumericForLoop:
    case Opcode::GenericForPrepare:
    case Opcode::GenericForPrepareNext:
    case Opcode::GenericForPrepareInext:
    case Opcode::GenericForLoop:
        VisitRange(Instr.A, Instr.A + 3);
        return;

    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
        for (const auto &Captured : Instr.Captures)
        {
            bool CapturesItself = Captured.Kind == CaptureKind::Value && Captured.Index == Instr.A;
            if (Captured.Kind != CaptureKind::Upvalue && !CapturesItself)
                Action(Captured.Index);
        }
        return;

    case Opcode::CloseUpvalues:
        VisitRange(Instr.A, StackEnd);
        return;

    case Opcode::NewClass:
        if (Instr.B != 255)
            Visit(Instr.B);
        return;

    default:
        return;
    }
}

void MoveBefore(const Prototype &Proto, const Instruction &Instr, RegisterSet &Live);
}
