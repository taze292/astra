#include "CodeChecks.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
class ConstantChecker
{
public:
    explicit ConstantChecker(const Prototype &Proto)
        : Proto(Proto), IsUsed(Proto.Constants.size()), IsPart(Proto.Constants.size())
    {
    }

    void Check()
    {
        for (const Constant &Value : Proto.Constants)
            ForEachPart(Value, [&](unsigned Index) { IsPart[Index] = true; });
        for (const Instruction &Instr : Proto.Instructions)
            if (const int Index = ConstantOf(Instr); Index >= 0)
                Use(Instr, Index);
        for (const FeedbackSlot &Slot : Proto.Feedback)
            if (Slot.Kind == FeedbackKind::Construct)
                IsUsed[Slot.Value] = true;
        for (std::size_t Index = Proto.Constants.size(); Index-- > 0;)
            if (IsUsed[Index])
                ForEachPart(Proto.Constants[Index], [&](unsigned Part) { IsUsed[Part] = true; });

        for (std::size_t Index = 0; Index < IsUsed.size(); ++Index)
            if (!IsUsed[Index] && !CanBeUnused(Proto.Constants[Index].Kind))
                throw Error("Constant " + std::to_string(Index) + " is not used");
    }

private:
    const Prototype &Proto;
    std::vector<bool> IsUsed;
    std::vector<bool> IsPart;
    int Newest = -1;

    static bool CanBeUnused(ConstantKind Kind)
    {
        return Kind == ConstantKind::Nil || Kind == ConstantKind::Boolean || Kind == ConstantKind::Number;
    }

    // Luau adds a constant when it is needed for the first time, and may add numbers earlier

    void Use(const Instruction &Instr, int Index)
    {
        const bool IsNew = !IsUsed[unsigned(Index)] && !IsPart[unsigned(Index)];
        const bool IsNumber = Proto.Constants[unsigned(Index)].Kind == ConstantKind::Number;
        if (IsNew && Index < Newest && !IsNumber && IsAddedInOrder(Instr.Op))
            throw Error("The constants are not in order at PC " + std::to_string(Instr.Pc));
        IsUsed[unsigned(Index)] = true;
        Newest = std::max(Newest, Index);
    }

    static bool IsAddedInOrder(Opcode Op)
    {
        switch (Op)
        {
        case Opcode::LoadConstant:
        case Opcode::LoadConstantExtended:
        case Opcode::GetImport:
        case Opcode::GetGlobal:
        case Opcode::NameCall:
        case Opcode::JumpCompareString:
            return true;
        default:
            return false;
        }
    }

    // Constants of an instruction or of another constant

    static int ConstantOf(const Instruction &Instr)
    {
        switch (Instr.Op)
        {
        case Opcode::LoadConstant:
        case Opcode::GetImport:
        case Opcode::DuplicateTable:
        case Opcode::DuplicateClosure:
            return Instr.D;

        case Opcode::LoadConstantExtended:
        case Opcode::FastCall2Constant:
        case Opcode::GetGlobal:
        case Opcode::SetGlobal:
        case Opcode::GetTableString:
        case Opcode::SetTableString:
        case Opcode::GetUserdataString:
        case Opcode::SetUserdataString:
        case Opcode::NameCall:
        case Opcode::NameCallUserdata:
        case Opcode::NewClass:
            return int(Instr.Aux);

        case Opcode::NewClassMember:
            return Instr.B ? -1 : int(Instr.Aux);

        case Opcode::JumpCompareNumber:
        case Opcode::JumpCompareString:
            return int(Instr.Aux & 0xffffff);

        case Opcode::AddConstant:
        case Opcode::SubtractConstant:
        case Opcode::MultiplyConstant:
        case Opcode::DivideConstant:
        case Opcode::ModuloConstant:
        case Opcode::PowerConstant:
        case Opcode::FloorDivideConstant:
        case Opcode::AndConstant:
        case Opcode::OrConstant:
            return int(Instr.C);

        case Opcode::ConstantSubtract:
        case Opcode::ConstantDivide:
            return int(Instr.B);

        default:
            return -1;
        }
    }

    template <typename Function> static void ForEachPart(const Constant &Value, Function Action)
    {
        if (Value.Kind == ConstantKind::Import)
            for (unsigned Name = 0; Name < Value.Index >> 30; ++Name)
                Action((Value.Index >> (20 - 10 * Name)) & 1023);
        if (Value.Kind == ConstantKind::ClassShape)
            Action(Value.Index);
        for (const auto &[Key, Content] : Value.Entries)
        {
            Action(Key);
            if (Value.Kind == ConstantKind::TableWithConstants && Content >= 0)
                Action(unsigned(Content));
        }
    }
};
}

void CheckConstants(const Prototype &Proto)
{
    ConstantChecker(Proto).Check();
}
}
