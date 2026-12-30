#include "CodeChecks.hpp"
#include "RegisterUse.hpp"

namespace Astra
{
namespace
{
constexpr std::uint32_t HighBit = 0x80000000u;

class InstructionChecker
{
public:
    InstructionChecker(const Instruction &Instr, const Prototype &Proto, unsigned Version, bool IsStrict)
        : Instr(Instr), Proto(Proto), Version(Version), IsStrict(IsStrict)
    {
    }

    void Check() const
    {
        CheckOpcode();
        CheckConstants();
        CheckRegisters();
        if (IsStrict)
            CheckOperands();
    }

private:
    const Instruction &Instr;
    const Prototype &Proto;
    unsigned Version;
    bool IsStrict;

    // Opcodes and operands

    void CheckOpcode() const
    {
        if (Instr.Op == Opcode::Nop || Instr.Op == Opcode::Break || Instr.Op == Opcode::NativeCall)
            throw Error(OpcodeName(Instr.Op) + " only exists while a script runs; supply original serialized bytecode");
        if (IsStrict && FirstVersion(Instr.Op) > Version)
            throw Error(OpcodeName(Instr.Op) + " requires bytecode version " + std::to_string(FirstVersion(Instr.Op)) +
                        " or newer");
    }

    void Require(bool IsValid) const
    {
        if (!IsValid)
            throw Error(OpcodeName(Instr.Op) + " has an invalid operand at PC " + std::to_string(Instr.Pc));
    }

    void CheckOperands() const
    {
        const bool IsOldLoopStart = Instr.Op == Opcode::Jump && Version <= 2;
        if (!IsOldLoopStart)
            Require((Proto.Code[Instr.Pc] & UnusedOperandBits(Instr.Op)) == 0);

        switch (Instr.Op)
        {
        case Opcode::LoadBoolean:
            Require(Instr.B <= 1 && Instr.C <= 1);
            break;
        case Opcode::NewClassMember:
            Require(Instr.B <= 1);
            break;
        case Opcode::Return:
            Require(Instr.B != 1 || Instr.A == 0);
            break;
        case Opcode::NewTable:
            Require(Instr.B <= 33);
            break;
        case Opcode::GetVarargs:
            Require(Instr.B != 1);
            break;
        case Opcode::Concat:
            Require(Instr.B < Instr.C);
            break;
        case Opcode::SetList:
            Require(Instr.C != 1 && Instr.Aux != 0);
            break;
        case Opcode::LoadConstantExtended:
            Require(Instr.Aux > 32767);
            break;
        case Opcode::FastCall3:
            Require(Instr.Aux <= 0xffff);
            break;
        case Opcode::FastProtectedCall:
        case Opcode::NewClass:
            Require((Instr.Op == Opcode::NewClass ? Instr.C : Instr.A) <= 1);
            break;

        case Opcode::JumpCompareNil:
            Require((Instr.Aux & ~HighBit) == 0);
            break;
        case Opcode::JumpCompareBoolean:
            Require((Instr.Aux & ~HighBit) <= 1);
            break;
        case Opcode::JumpCompareNumber:
        case Opcode::JumpCompareString:
            Require((Instr.Aux & ~HighBit) <= 0xffffff);
            break;
        case Opcode::GenericForLoop:
            Require((Instr.Aux & ~HighBit) <= 255);
            Require((Instr.Aux & HighBit) == 0 || (Instr.Aux & 255) <= 2);
            break;

        case Opcode::GetGlobal:
        case Opcode::SetGlobal:
        case Opcode::GetTableString:
        case Opcode::SetTableString:
        case Opcode::NameCall:
        case Opcode::GetUserdataString:
        case Opcode::SetUserdataString:
        case Opcode::NameCallUserdata:
            if (Instr.C != ConstantAt(Instr.Aux).NameHash)
                throw Error("The hash of a name is wrong at PC " + std::to_string(Instr.Pc));
            break;

        case Opcode::GetPrivateField:
            Require(Instr.Aux >> 10 == 0);
            break;
        case Opcode::SetPrivateField:
            Require(Instr.Aux >> 8 == 0);
            break;

        default:
            break;
        }
    }

    // Constants

    const Constant &ConstantAt(unsigned Index) const
    {
        if (Index >= Proto.Constants.size())
            throw Error("Constant index out of range");
        return Proto.Constants[Index];
    }

    void RequireKind(unsigned Index, ConstantKind Kind, const char *Message) const
    {
        if (ConstantAt(Index).Kind != Kind)
            throw Error(Message);
    }

    void RequireValue(unsigned Index) const
    {
        switch (ConstantAt(Index).Kind)
        {
        case ConstantKind::Import:
        case ConstantKind::Table:
        case ConstantKind::TableWithConstants:
        case ConstantKind::Closure:
        case ConstantKind::ClassShape:
            throw Error("Expected a constant with a simple value");
        default:
            break;
        }
    }

    void CheckName(const Constant &Value) const
    {
        if (IsStrict && !Value.IsName)
            throw Error("A global or method has an impossible name");
    }

    void CheckConstants() const
    {
        switch (Instr.Op)
        {
        case Opcode::Capture:
            throw Error("Orphan CAPTURE instruction");

        case Opcode::LoadConstant:
            RequireValue(unsigned(Instr.D));
            break;
        case Opcode::LoadConstantExtended:
        case Opcode::FastCall2Constant:
            RequireValue(Instr.Aux);
            break;

        case Opcode::DuplicateTable:
        {
            ConstantKind Kind = ConstantAt(unsigned(Instr.D)).Kind;
            if (Kind != ConstantKind::Table && Kind != ConstantKind::TableWithConstants)
                throw Error("DUPTABLE needs a table template constant");
            break;
        }

        case Opcode::GetGlobal:
        case Opcode::SetGlobal:
        case Opcode::NameCall:
            RequireKind(Instr.Aux, ConstantKind::String, "Expected a string constant");
            CheckName(ConstantAt(Instr.Aux));
            break;
        case Opcode::GetTableString:
        case Opcode::SetTableString:
            RequireKind(Instr.Aux, ConstantKind::String, "Expected a string constant");
            break;
        case Opcode::GetUserdataString:
        case Opcode::SetUserdataString:
        case Opcode::NameCallUserdata:
            RequireKind(Instr.Aux, ConstantKind::String, "Expected userdata member name");
            break;

        case Opcode::GetImport:
            RequireKind(unsigned(Instr.D), ConstantKind::Import, "GETIMPORT needs an import constant");
            if (Instr.Aux != ConstantAt(unsigned(Instr.D)).Index)
                throw Error("GETIMPORT path is different from its constant");
            break;

        case Opcode::AddConstant:
        case Opcode::SubtractConstant:
        case Opcode::MultiplyConstant:
        case Opcode::DivideConstant:
        case Opcode::ModuloConstant:
        case Opcode::PowerConstant:
        case Opcode::FloorDivideConstant:
            RequireKind(Instr.C, ConstantKind::Number, "Expected a number constant");
            break;
        case Opcode::AndConstant:
        case Opcode::OrConstant:
            RequireValue(Instr.C);
            break;
        case Opcode::ConstantSubtract:
        case Opcode::ConstantDivide:
            RequireKind(Instr.B, ConstantKind::Number, "Expected a number constant");
            break;

        case Opcode::JumpCompareNumber:
            RequireKind(Instr.Aux & 0xffffff, ConstantKind::Number, "Expected a number constant");
            break;
        case Opcode::JumpCompareString:
            RequireKind(Instr.Aux & 0xffffff, ConstantKind::String, "Expected a string constant");
            break;

        case Opcode::GetUpvalue:
        case Opcode::SetUpvalue:
            if (Instr.B >= Proto.UpvalueCount)
                throw Error("Upvalue index out of range");
            break;

        case Opcode::GetPrivateField:
        case Opcode::SetPrivateField:
            if (Instr.C >= Proto.UpvalueCount)
                throw Error("Upvalue index out of range");
            break;

        case Opcode::NewClass:
            RequireKind(Instr.Aux, ConstantKind::ClassShape, "NEWCLASS needs a class shape constant");
            break;
        case Opcode::Construct:
            if (Instr.Aux >= Proto.Feedback.size() || Proto.Feedback[Instr.Aux].Kind != FeedbackKind::Construct)
                throw Error("CONSTRUCT needs a table template");
            break;
        case Opcode::NewClassMember:
        {
            bool IsPrivate = (Instr.B & 1) != 0;
            if (!IsPrivate)
                RequireKind(Instr.Aux, ConstantKind::String, "Expected a string constant");
            break;
        }

        default:
            break;
        }
    }

    // Registers

    void CheckRegister(unsigned Register) const
    {
        if (Register >= Proto.StackSize)
            throw Error("Register index out of range");
    }

    void CheckRegisters() const
    {
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            CheckRegister(Register);

        switch (Instr.Op)
        {
        case Opcode::Move:
        case Opcode::GetTableString:
        case Opcode::GetUserdataString:
        case Opcode::NameCall:
        case Opcode::NameCallUserdata:
        case Opcode::Not:
        case Opcode::Negate:
        case Opcode::Length:
        case Opcode::GetTableNumber:
        case Opcode::AddConstant:
        case Opcode::SubtractConstant:
        case Opcode::MultiplyConstant:
        case Opcode::DivideConstant:
        case Opcode::ModuloConstant:
        case Opcode::PowerConstant:
        case Opcode::AndConstant:
        case Opcode::OrConstant:
        case Opcode::FloorDivideConstant:
        case Opcode::FastCall1:
        case Opcode::FastCall2Constant:
        case Opcode::Construct:
        case Opcode::GetPrivateField:
            CheckRegister(Instr.B);
            break;

        case Opcode::SetGlobal:
        case Opcode::SetUpvalue:
        case Opcode::JumpIf:
        case Opcode::JumpIfNot:
        case Opcode::ComparePrototype:
        case Opcode::JumpCompareNil:
        case Opcode::JumpCompareBoolean:
        case Opcode::JumpCompareNumber:
        case Opcode::JumpCompareString:
        case Opcode::CloseUpvalues:
        case Opcode::FinishConstruct:
            CheckRegister(Instr.A);
            break;

        case Opcode::ConstantSubtract:
        case Opcode::ConstantDivide:
            CheckRegister(Instr.C);
            break;

        case Opcode::SetTableString:
        case Opcode::SetUserdataString:
        case Opcode::SetTableNumber:
        case Opcode::SetPrivateField:
            CheckRegister(Instr.A);
            CheckRegister(Instr.B);
            break;

        case Opcode::NewClassMember:
            CheckRegister(Instr.A);
            CheckRegister(Instr.C);
            break;

        case Opcode::Add:
        case Opcode::Subtract:
        case Opcode::Multiply:
        case Opcode::Divide:
        case Opcode::Modulo:
        case Opcode::Power:
        case Opcode::And:
        case Opcode::Or:
        case Opcode::FloorDivide:
            CheckRegister(Instr.B);
            CheckRegister(Instr.C);
            break;

        case Opcode::GetTable:
        case Opcode::SetTable:
            CheckRegister(Instr.A);
            CheckRegister(Instr.B);
            CheckRegister(Instr.C);
            break;

        case Opcode::JumpIfEqual:
        case Opcode::JumpIfLessEqual:
        case Opcode::JumpIfLess:
        case Opcode::JumpIfNotEqual:
        case Opcode::JumpIfNotLessEqual:
        case Opcode::JumpIfNotLess:
            CheckRegister(Instr.A);
            CheckRegister(Instr.Aux);
            break;

        case Opcode::Concat:
            CheckRegister(Instr.B);
            CheckRegister(Instr.C);
            if (Instr.B > Instr.C)
                throw Error("Invalid CONCAT range");
            break;

        case Opcode::Call:
        case Opcode::CallFeedback:
            CheckRegister(Instr.A);
            if (Instr.B)
                CheckRegister(Instr.A + Instr.B - 1);
            break;

        case Opcode::Return:
            if (Instr.B != 1)
                CheckRegister(Instr.A);
            if (Instr.B > 1)
                CheckRegister(Instr.A + Instr.B - 2);
            break;

        case Opcode::SetList:
            CheckRegister(Instr.A);
            CheckRegister(Instr.B);
            if (Instr.C > 1)
                CheckRegister(Instr.B + Instr.C - 2);
            break;

        case Opcode::NumericForPrepare:
        case Opcode::NumericForLoop:
            CheckRegister(Instr.A + 2);
            break;
        case Opcode::GenericForPrepare:
            CheckRegister(Instr.A + 3);
            break;
        case Opcode::GenericForPrepareNext:
        case Opcode::GenericForPrepareInext:
            CheckRegister(Instr.A + 4);
            break;

        case Opcode::GenericForLoop:
        {
            unsigned VariableCount = Instr.Aux & 255;
            CheckRegister(Instr.A + 2 + VariableCount);
            if (!VariableCount)
                throw Error("Empty generic loop");
            break;
        }

        case Opcode::FastCall2:
            CheckRegister(Instr.B);
            CheckRegister(Instr.Aux & 255);
            break;
        case Opcode::FastCall3:
            CheckRegister(Instr.B);
            CheckRegister(Instr.Aux & 255);
            CheckRegister((Instr.Aux >> 8) & 255);
            break;

        case Opcode::NewClass:
            if (Instr.B != 255)
                CheckRegister(Instr.B);
            break;

        default:
            break;
        }
    }
};
}

void CheckInstruction(const Instruction &Instr, const Prototype &Proto, unsigned Version, bool IsStrict)
{
    InstructionChecker(Instr, Proto, Version, IsStrict).Check();
}
}
