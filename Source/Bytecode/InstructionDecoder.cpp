#include "Bytecode.hpp"
#include "RegisterUse.hpp"

namespace Astra
{
namespace
{
class InstructionDecoder
{
public:
    InstructionDecoder(Chunk &Parsed, unsigned PrototypeId, OpcodeEncoding Encoding, bool LegacyClassOpcodes)
        : Parsed(Parsed), Proto(Parsed.Prototypes[PrototypeId]), PrototypeId(PrototypeId), Encoding(Encoding),
          HasLegacyClasses(Parsed.Version == 100 && LegacyClassOpcodes)
    {
    }

    void Decode()
    {
        Proto.Instructions.clear();
        Proto.Instructions.reserve(Proto.Code.size());
        Proto.PcToInstruction.assign(Proto.Code.size(), -1);

        for (unsigned Pc = 0; Pc < Proto.Code.size();)
        {
            Instruction Instr = DecodeInstruction(Pc);
            if (Instr.Op == Opcode::NewClosure || Instr.Op == Opcode::DuplicateClosure)
                DecodeCaptures(Instr);
            CheckConstants(Instr);
            CheckRegisters(Instr);

            Proto.PcToInstruction[Pc] = int(Proto.Instructions.size());
            Pc = Instr.NextPc;
            Proto.Instructions.push_back(std::move(Instr));
        }

        CheckJumps();
        if (Proto.Instructions.empty())
            throw Error("Empty prototype");
    }

private:
    Chunk &Parsed;
    Prototype &Proto;
    unsigned PrototypeId;
    OpcodeEncoding Encoding;
    bool HasLegacyClasses;

    // Reading opcodes and constants

    unsigned OpcodeNumber(std::uint32_t Word) const
    {
        unsigned Number = Word & 255;
        return Encoding == OpcodeEncoding::Roblox ? (Number * 203) & 255 : Number;
    }

    Opcode CheckedOpcode(unsigned Number) const
    {
        if (HasLegacyClasses && Number > LegacyOpcode::NewClass)
            throw Error("Unknown opcode " + std::to_string(Number) + " for Luau 0.732-0.734 class bytecode");
        if (Number >= OpcodeCount)
            throw Error("Unknown opcode " + std::to_string(Number));
        return Opcode(Number);
    }

    bool IsLegacyOpcode(unsigned Number) const
    {
        if (Parsed.Version <= 2)
            return Number == LegacyOpcode::GenericForLoopInext || Number == LegacyOpcode::GenericForLoopNext ||
                   Number == LegacyOpcode::JumpIfEqualConstant || Number == LegacyOpcode::JumpIfNotEqualConstant;
        return HasLegacyClasses && Number == LegacyOpcode::NewClass;
    }

    std::uint32_t AuxWord(unsigned Pc) const
    {
        if (Pc + 2 > Proto.Code.size())
            throw Error("Missing AUX word");
        return Proto.Code[Pc + 1];
    }

    const Constant &ConstantAt(unsigned Index) const
    {
        if (Index >= Proto.Constants.size())
            throw Error("Constant index out of range");
        return Proto.Constants[Index];
    }

    // Decoding instructions

    Instruction DecodeInstruction(unsigned Pc) const
    {
        std::uint32_t Word = Proto.Code[Pc];

        Instruction Instr;
        Instr.Pc = Pc;
        Instr.A = (Word >> 8) & 255;
        Instr.B = (Word >> 16) & 255;
        Instr.C = (Word >> 24) & 255;
        Instr.D = std::int32_t(Word) >> 16;
        Instr.E = std::int32_t(Word) >> 8;

        unsigned Number = OpcodeNumber(Word);
        if (IsLegacyOpcode(Number))
        {
            DecodeLegacyInstruction(Instr, Number);
            return Instr;
        }

        Instr.Op = CheckedOpcode(Number);
        Instr.NextPc = Pc + InstructionWords(Instr.Op);
        if (InstructionWords(Instr.Op) == 2)
            Instr.Aux = AuxWord(Pc);
        return Instr;
    }

    void DecodeLegacyInstruction(Instruction &Instr, unsigned Number) const
    {
        constexpr std::uint32_t HighBit = 0x80000000u;

        if (Number == LegacyOpcode::GenericForLoopInext || Number == LegacyOpcode::GenericForLoopNext)
        {
            Instr.Op = Opcode::GenericForLoop;
            Instr.NextPc = Instr.Pc + 1;
            Instr.Aux = 2 | (Number == LegacyOpcode::GenericForLoopInext ? HighBit : 0u);
            return;
        }

        std::uint32_t Aux = AuxWord(Instr.Pc);
        Instr.NextPc = Instr.Pc + 2;

        if (Number == LegacyOpcode::NewClass)
        {
            Instr.Op = Opcode::NewClass;
            Instr.Aux = Aux;
            return;
        }

        std::uint32_t NotEqual = Number == LegacyOpcode::JumpIfNotEqualConstant ? HighBit : 0u;
        const Constant &Value = ConstantAt(Aux);
        switch (Value.Kind)
        {
        case ConstantKind::Nil:
            Instr.Op = Opcode::JumpCompareNil;
            Instr.Aux = NotEqual;
            break;
        case ConstantKind::Boolean:
            Instr.Op = Opcode::JumpCompareBoolean;
            Instr.Aux = NotEqual | (Value.Index ? 1u : 0u);
            break;
        case ConstantKind::Number:
            Instr.Op = Opcode::JumpCompareNumber;
            Instr.Aux = NotEqual | Aux;
            break;
        case ConstantKind::String:
            Instr.Op = Opcode::JumpCompareString;
            Instr.Aux = NotEqual | Aux;
            break;
        default:
            throw Error("JUMPIFEQK compares with an unsupported constant");
        }
        if (Aux > 0xffffff)
            throw Error("JUMPIFEQK constant index out of range");
    }

    unsigned ChildPrototype(const Instruction &Instr) const
    {
        if (Instr.Op == Opcode::NewClosure)
        {
            if (unsigned(Instr.D) >= Proto.Children.size())
                throw Error("Child index out of range");
            return Proto.Children[Instr.D];
        }

        const Constant &Value = ConstantAt(unsigned(Instr.D));
        if (Value.Kind != ConstantKind::Closure)
            throw Error("DUPCLOSURE needs a closure constant");
        return Value.Index;
    }

    void DecodeCaptures(Instruction &Instr) const
    {
        unsigned Child = ChildPrototype(Instr);
        if (Child >= PrototypeId)
            throw Error("Closure references must precede their parent");

        for (unsigned Upvalue = 0; Upvalue < Parsed.Prototypes[Child].UpvalueCount; ++Upvalue)
        {
            if (Instr.NextPc >= Proto.Code.size())
                throw Error("Missing CAPTURE instruction");
            std::uint32_t Word = Proto.Code[Instr.NextPc++];
            if (CheckedOpcode(OpcodeNumber(Word)) != Opcode::Capture)
                throw Error("Expected CAPTURE instruction");

            unsigned KindNumber = (Word >> 8) & 255;
            unsigned Index = (Word >> 16) & 255;
            if (KindNumber > unsigned(CaptureKind::Upvalue))
                throw Error("Invalid capture kind");

            auto Kind = CaptureKind(KindNumber);
            if (Instr.Op == Opcode::DuplicateClosure && Kind == CaptureKind::Reference)
                throw Error("DUPCLOSURE cannot capture a reference");
            if (Kind != CaptureKind::Upvalue)
                CheckRegister(Index);
            else if (Index >= Proto.UpvalueCount)
                throw Error("Captured upvalue index out of range");
            Instr.Captures.push_back({Kind, Index});
        }
    }

    // Checking that instructions are valid

    void CheckConstants(const Instruction &Instr) const
    {
        auto RequireKind = [&](unsigned Index, ConstantKind Kind, const char *Message)
        {
            if (ConstantAt(Index).Kind != Kind)
                throw Error(Message);
        };

        switch (Instr.Op)
        {
        case Opcode::Capture:
            throw Error("Orphan CAPTURE instruction");

        case Opcode::LoadConstant:
            ConstantAt(unsigned(Instr.D));
            break;
        case Opcode::LoadConstantExtended:
        case Opcode::FastCall2Constant:
            ConstantAt(Instr.Aux);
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
        case Opcode::GetTableString:
        case Opcode::SetTableString:
        case Opcode::NameCall:
            RequireKind(Instr.Aux, ConstantKind::String, "Expected a string constant");
            break;
        case Opcode::GetUserdataString:
        case Opcode::SetUserdataString:
        case Opcode::NameCallUserdata:
            RequireKind(Instr.Aux & 65535, ConstantKind::String, "Expected userdata member name");
            break;

        case Opcode::GetImport:
        {
            RequireKind(unsigned(Instr.D), ConstantKind::Import, "GETIMPORT needs an import constant");
            unsigned NameCount = Instr.Aux >> 30;
            if (!NameCount)
                throw Error("Empty import path");
            for (unsigned Name = 0; Name < NameCount; ++Name)
                RequireKind((Instr.Aux >> (20 - 10 * Name)) & 1023, ConstantKind::String,
                            "Expected import path string");
            break;
        }

        case Opcode::AddConstant:
        case Opcode::SubtractConstant:
        case Opcode::MultiplyConstant:
        case Opcode::DivideConstant:
        case Opcode::ModuloConstant:
        case Opcode::PowerConstant:
        case Opcode::FloorDivideConstant:
        case Opcode::AndConstant:
        case Opcode::OrConstant:
            ConstantAt(Instr.C);
            break;
        case Opcode::ConstantSubtract:
        case Opcode::ConstantDivide:
            ConstantAt(Instr.B);
            break;

        case Opcode::JumpCompareNumber:
        case Opcode::JumpCompareString:
            ConstantAt(Instr.Aux & 0xffffff);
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

    void CheckRegister(unsigned Register) const
    {
        if (Register >= Proto.StackSize)
            throw Error("Register index out of range");
    }

    void CheckRegisters(const Instruction &Instr) const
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
        case Opcode::GenericForPrepare:
        case Opcode::GenericForPrepareNext:
        case Opcode::GenericForPrepareInext:
            CheckRegister(Instr.A + 2);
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

    void CheckJumps() const
    {
        for (const auto &Instr : Proto.Instructions)
        {
            bool Jumps = HasJumpOffset(Instr.Op) || Instr.Op == Opcode::JumpExtended ||
                         (Instr.Op == Opcode::LoadBoolean && Instr.C);
            int Target = Instr.JumpTarget();
            if (Jumps && (Target < 0 || Proto.InstructionAt(unsigned(Target)) < 0))
                throw Error("Jump target is outside code or inside AUX/CAPTURE words at PC " +
                            std::to_string(Instr.Pc));

            if (IsFastCall(Instr.Op))
            {
                int Call = Proto.InstructionAt(Instr.Pc + Instr.C + 1);
                if (Call < 0 || (Proto.Instructions[Call].Op != Opcode::Call &&
                                 Proto.Instructions[Call].Op != Opcode::CallFeedback))
                    throw Error("FASTCALL has no matching fallback CALL");
            }
        }
    }
};
}

int Instruction::JumpTarget() const
{
    if (HasJumpOffset(Op))
        return int(Pc) + 1 + D;
    if (Op == Opcode::JumpExtended)
        return int(Pc) + 1 + E;
    if (Op == Opcode::LoadBoolean && C)
        return int(Pc) + 1 + int(C);
    return -1;
}

void DecodeInstructions(Chunk &Parsed, OpcodeEncoding Encoding, bool LegacyClassOpcodes)
{
    for (unsigned PrototypeId = 0; PrototypeId < Parsed.Prototypes.size(); ++PrototypeId)
        InstructionDecoder(Parsed, PrototypeId, Encoding, LegacyClassOpcodes).Decode();
    Parsed.Encoding = Encoding;
}
}
