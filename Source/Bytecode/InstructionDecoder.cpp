#include "Bytecode.hpp"
#include "CodeChecks.hpp"

namespace Astra
{
namespace
{
class InstructionDecoder
{
public:
    InstructionDecoder(Chunk &Parsed, unsigned PrototypeId, OpcodeEncoding Encoding, const Options &Settings)
        : Parsed(Parsed), Proto(Parsed.Prototypes[PrototypeId]), PrototypeId(PrototypeId), Encoding(Encoding),
          HasLegacyClasses(Parsed.Version == 100 && Settings.LegacyClassOpcodes), IsStrict(Settings.StrictChecks)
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
            CheckInstruction(Instr, Proto, Parsed.Version, IsStrict);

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
    bool IsStrict;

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

    static void SetOperands(Instruction &Instr, std::uint32_t Word)
    {
        Instr.A = (Word >> 8) & 255;
        Instr.B = (Word >> 16) & 255;
        Instr.C = (Word >> 24) & 255;
        Instr.D = std::int32_t(Word) >> 16;
        Instr.E = std::int32_t(Word) >> 8;
    }

    Instruction DecodeInstruction(unsigned Pc) const
    {
        std::uint32_t Word = Proto.Code[Pc];

        Instruction Instr;
        Instr.Pc = Pc;
        SetOperands(Instr, Word);

        unsigned Number = OpcodeNumber(Word);
        if (IsLegacyOpcode(Number))
        {
            DecodeLegacyInstruction(Instr, Number);
            return Instr;
        }

        Instr.Op = CheckedOpcode(Number);
        const bool IsOldLoopStart = Instr.Op == Opcode::Jump && Parsed.Version <= 2;
        if (!IsOldLoopStart)
            SetOperands(Instr, Word & UsedOperandBits(Instr.Op));
        Instr.NextPc = Pc + InstructionWords(Instr.Op);
        if (InstructionWords(Instr.Op) == 2)
            Instr.Aux = AuxWord(Pc) & UsedAuxBits(Instr.Op);
        if (Instr.Op == Opcode::GetImport)
            Instr.Aux &= UsedImportBits(Instr.Aux);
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
            if (Kind != CaptureKind::Upvalue && Index >= Proto.StackSize)
                throw Error("Register index out of range");
            if (Kind == CaptureKind::Upvalue && Index >= Proto.UpvalueCount)
                throw Error("Captured upvalue index out of range");
            Instr.Captures.push_back({Kind, Index});
        }
    }

    // Checking that instructions are valid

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

PrivateMember Instruction::AccessedMember() const
{
    return {Aux & 255, (Aux >> 8 & 1) != 0, (Aux >> 9 & 1) != 0};
}

void DecodeInstructions(Chunk &Parsed, OpcodeEncoding Encoding, const Options &Settings)
{
    for (unsigned PrototypeId = 0; PrototypeId < Parsed.Prototypes.size(); ++PrototypeId)
    {
        InstructionDecoder(Parsed, PrototypeId, Encoding, Settings).Decode();
        if (Settings.StrictChecks)
            CheckFunction(Parsed, PrototypeId);
    }
    Parsed.Encoding = Encoding;
}
}
