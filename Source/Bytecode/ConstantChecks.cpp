#include "CodeChecks.hpp"

#include <algorithm>
#include <limits>

namespace Astra
{
namespace
{
class ConstantChecker
{
public:
    explicit ConstantChecker(const Prototype &Proto)
        : Proto(Proto), IsUsed(Proto.Constants.size()), IsPart(Proto.Constants.size()), IsEarly(Proto.Constants.size())
    {
    }

    void Check()
    {
        for (const Constant &Value : Proto.Constants)
            ForEachPart(Value, [&](unsigned Index) { IsPart[Index] = true; });
        for (std::size_t Node = 0; Node < Proto.Instructions.size(); ++Node)
        {
            const Instruction &Instr = Proto.Instructions[Node];
            if (Instr.Op == Opcode::NewClass)
                StartClass(Node);
            else if (const int Index = ConstantOf(Instr); Index >= 0)
                Use(Instr, Index);
            if (Node == ClassEnd)
                FinishClass();
        }
        if (CanHaveEarly)
            MarkEarly(int(Proto.Constants.size()));
        for (std::size_t Index = Proto.Constants.size(); Index-- > 0;)
            if (IsUsed[Index])
                ForEachPart(Proto.Constants[Index], [&](unsigned Part) { IsUsed[Part] = true; });

        for (std::size_t Index = 0; Index < IsUsed.size(); ++Index)
            if (!IsUsed[Index] && !IsEarly[Index] && !CanBeUnused(Index))
                throw Error("Constant " + std::to_string(Index) + " is not used");
    }

private:
    static constexpr std::size_t MaxShortIndex = 32767;
    static constexpr std::size_t None = std::numeric_limits<std::size_t>::max();

    const Prototype &Proto;
    std::vector<bool> IsUsed;
    std::vector<bool> IsPart;
    std::vector<bool> IsEarly;
    int Newest = -1;
    bool CanHaveEarly = false;

    std::size_t ClassStart = 0;
    std::size_t ClassEnd = None;

    bool CanBeUnused(std::size_t Index) const
    {
        switch (Proto.Constants[Index].Kind)
        {
        case ConstantKind::Nil:
        case ConstantKind::Boolean:
        case ConstantKind::Number:
            return true;
        case ConstantKind::Table:
        case ConstantKind::TableWithConstants:
        case ConstantKind::Closure:
        case ConstantKind::Import:
            return Index > MaxShortIndex;
        default:
            return false;
        }
    }

    // Luau adds a constant when it is needed for the first time, and may add numbers earlier

    void Use(const Instruction &Instr, int Index)
    {
        const auto Position = unsigned(Index);
        const ConstantKind Kind = Proto.Constants[Position].Kind;
        const bool IsNew = !IsUsed[Position] && !IsPart[Position] && !IsEarly[Position];
        if (IsNew && Index < Newest && Kind != ConstantKind::Number && IsAddedInOrder(Instr.Op))
            FailOrder(Instr);
        IsUsed[Position] = true;

        const bool IsTable = Kind == ConstantKind::Table || Kind == ConstantKind::TableWithConstants;
        if (Index > Newest)
        {
            if (IsTable || CanHaveEarly)
                MarkEarly(Index);
            Newest = Index;
            CanHaveEarly = false;
        }
        else
            CanHaveEarly |= IsTable;
    }

    [[noreturn]] static void FailOrder(const Instruction &Instr)
    {
        throw Error("The constants are not in order at PC " + std::to_string(Instr.Pc));
    }

    // Luau adds every value of a table before the table, also those that a later value with the same key replaces

    void MarkEarly(int End)
    {
        std::fill(IsEarly.begin() + Newest + 1, IsEarly.begin() + End, true);
    }

    // Luau adds the constant of a class after everything inside of the class

    void StartClass(std::size_t Node)
    {
        ClassStart = Node;
        ClassEnd = Node;
        for (std::size_t Next = Node + 1; Next < Proto.Instructions.size(); ++Next)
        {
            const Instruction &Instr = Proto.Instructions[Next];
            if (Instr.Op == Opcode::NewClass)
                break;
            if (Instr.Op == Opcode::NewClassMember && Instr.A == Proto.Instructions[Node].A)
                ClassEnd = Next;
        }
    }

    void FinishClass()
    {
        const Instruction &Class = Proto.Instructions[ClassStart];
        if (int(Class.Aux) <= Newest)
            FailOrder(Class);
        Use(Class, int(Class.Aux));
        ClassEnd = None;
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

    int ConstantOf(const Instruction &Instr) const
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
            return int(Instr.Aux);

        case Opcode::NewClassMember:
            return Instr.B ? -1 : int(Instr.Aux);

        case Opcode::Construct:
            return int(Proto.Feedback[Instr.Aux].Value);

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
