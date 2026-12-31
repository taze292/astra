#pragma once

#include "Astra/Decompiler.hpp"
#include "Opcodes.hpp"

#include <array>
#include <bitset>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Astra
{
using RegisterSet = std::bitset<256>;

struct Constant
{
    ConstantKind Kind = ConstantKind::Nil;
    std::uint8_t NameHash = 0;
    bool IsName = false;
    bool IsNegative = false;
    std::uint32_t Index = 0;
    unsigned PrivateFieldCount = 0;
    unsigned PrivateMethodCount = 0;
    std::string Text;
    double Number = 0;
    std::array<double, 4> Vector{};
    std::uint64_t Integer = 0;
    std::vector<std::pair<unsigned, int>> Entries;
};

struct DebugLocal
{
    std::string Name;
    unsigned StartPc = 0;
    unsigned EndPc = 0;
    unsigned Register = 0;
};

struct FeedbackSlot
{
    FeedbackKind Kind = FeedbackKind::CallTarget;
    unsigned Value = 0;
};

struct Capture
{
    CaptureKind Kind = CaptureKind::Value;
    unsigned Index = 0;
};

struct PrivateMember
{
    unsigned Index = 0;
    bool IsMethod = false;
    bool IsCalled = false;
};

struct Instruction
{
    Opcode Op = Opcode::Nop;
    bool HasOneResult = false;
    bool IsRestoredArgument = false;
    unsigned Pc = 0;
    unsigned NextPc = 0;
    unsigned A = 0;
    unsigned B = 0;
    unsigned C = 0;
    int D = 0;
    int E = 0;
    std::uint32_t Aux = 0;
    std::vector<Capture> Captures;

    int JumpTarget() const;
    PrivateMember AccessedMember() const;
};

struct Prototype
{
    unsigned StackSize = 0;
    unsigned ParameterCount = 0;
    unsigned UpvalueCount = 0;
    unsigned Flags = 0;
    bool IsVararg = false;
    unsigned Line = 0;
    std::string Name;

    std::vector<std::uint32_t> Code;
    std::size_t CodeOffset = 0;

    std::vector<Constant> Constants;
    std::vector<unsigned> Children;
    std::vector<unsigned> Lines;
    std::string_view TypeInformation;
    std::vector<DebugLocal> Locals;
    std::vector<std::string> UpvalueNames;
    std::vector<FeedbackSlot> Feedback;
    std::vector<Instruction> Instructions;

    std::vector<int> PcToInstruction;

    RegisterSet ChangedUpvalues;
    bool UsesFirstParameter = false;
    unsigned AddedRegisters = 0;
    unsigned AddedConstants = 0;
    unsigned AddedUpvalues = 0;

    bool IsSimplified = false;
    bool HasUnusualLayout = false;

    unsigned OpenEnd() const
    {
        return StackSize - AddedRegisters;
    }

    int InstructionAt(unsigned Pc) const
    {
        return Pc < PcToInstruction.size() ? PcToInstruction[Pc] : -1;
    }
};

struct Chunk
{
    unsigned Version = 0;
    unsigned TypeVersion = 0;
    unsigned MainPrototype = 0;
    OpcodeEncoding Encoding = OpcodeEncoding::Plain;
    std::vector<Prototype> Prototypes;
};

Chunk ReadBytecode(std::string_view Data, const Options &Settings);

void DecodeInstructions(Chunk &Parsed, OpcodeEncoding Encoding, const Options &Settings);
}
