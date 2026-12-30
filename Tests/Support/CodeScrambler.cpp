#include "CodeScrambler.hpp"

#include "ByteReader.hpp"
#include "Bytecode.hpp"

#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Astra::Tests
{
// Random numbers

std::uint32_t RandomNumbers::Next()
{
    State ^= State << 13;
    State ^= State >> 17;
    State ^= State << 5;
    return State;
}

unsigned RandomNumbers::Below(unsigned Limit)
{
    return (Next() >> 8) % Limit;
}

bool RandomNumbers::Chance(unsigned Percent)
{
    return Below(100) < Percent;
}

namespace
{
std::uint32_t PlainJump()
{
    return std::uint32_t(Opcode::Jump);
}

std::string VarInt(std::size_t Value)
{
    std::string Bytes;
    do
    {
        const bool HasMore = Value > 127;
        Bytes += char((Value & 127) | (HasMore ? 128 : 0));
        Value >>= 7;
    } while (Value);
    return Bytes;
}

// Moving the blocks of one function

class FunctionScrambler
{
public:
    FunctionScrambler(const Prototype &Proto, RandomNumbers &Random, const ScrambleSettings &Settings)
        : Proto(Proto), Random(Random), Settings(Settings)
    {
    }

    std::vector<std::uint32_t> Run()
    {
        SplitBlocks();
        ChooseOrder();
        for (unsigned Block : Order)
            WriteBlock(Block);
        for (auto [Pc, Block] : Jumps)
            SetJump(Pc, Starts[Block]);
        return Code;
    }

private:
    const Prototype &Proto;
    RandomNumbers &Random;
    const ScrambleSettings &Settings;

    std::vector<unsigned> BlockAt;
    std::vector<unsigned> FirstNodes;
    std::vector<unsigned> Order;
    std::vector<unsigned> Starts;
    std::vector<std::uint32_t> Code;
    std::vector<std::pair<unsigned, unsigned>> Jumps;

    void SplitBlocks()
    {
        const auto &Instructions = Proto.Instructions;
        std::vector<bool> StartsBlock(Instructions.size() + 1);
        StartsBlock[0] = true;
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            const auto &Instr = Instructions[Node];
            if (Instr.JumpTarget() >= 0)
                StartsBlock[unsigned(Proto.InstructionAt(unsigned(Instr.JumpTarget())))] = true;
            if (Instr.JumpTarget() >= 0 || Instr.Op == Opcode::Return)
                StartsBlock[Node + 1] = true;
        }
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            if (StartsBlock[Node])
                FirstNodes.push_back(Node);
            BlockAt.push_back(unsigned(FirstNodes.size()) - 1);
        }
        Starts.resize(FirstNodes.size());
    }

    void ChooseOrder()
    {
        Order.resize(FirstNodes.size());
        std::iota(Order.begin(), Order.end(), 0u);
        if (!Settings.MoveBlocks)
            return;
        for (std::size_t Index = Order.size(); Index-- > 2;)
            std::swap(Order[Index], Order[1 + Random.Below(unsigned(Index))]);
    }

    void AddDeadJump()
    {
        const unsigned Register = Proto.StackSize;
        const bool IsTrue = Random.Chance(50);
        auto Word = [&](Opcode Op, unsigned B)
        {
            return std::uint32_t(Op) | (Register << 8) | (B << 16);
        };
        Code.push_back(Word(Opcode::LoadBoolean, IsTrue));
        Jumps.emplace_back(unsigned(Code.size()), Random.Below(unsigned(FirstNodes.size())));
        switch (Random.Below(3))
        {
        case 0:
            Code.push_back(Word(IsTrue ? Opcode::JumpIfNot : Opcode::JumpIf, 0));
            break;
        case 1:
            Code.push_back(Word(Opcode::JumpCompareBoolean, 0));
            Code.push_back(IsTrue ? 0 : 1);
            break;
        default:
            Code.push_back(Word(Opcode::JumpIfNotEqual, 0));
            Code.push_back(Register);
            break;
        }
    }

    void JumpTo(unsigned Block)
    {
        if (Random.Chance(Settings.DeadJumps))
            AddDeadJump();
        Jumps.emplace_back(unsigned(Code.size()), Block);
        Code.push_back(PlainJump());
    }

    unsigned ThroughExtraJump(unsigned Block)
    {
        if (!Random.Chance(Settings.ExtraJumps))
            return Block;
        Starts.push_back(None);
        Islands.emplace_back(unsigned(Starts.size()) - 1, Block);
        return unsigned(Starts.size()) - 1;
    }

    void WriteBlock(unsigned Block)
    {
        const unsigned First = FirstNodes[Block];
        const unsigned End =
            Block + 1 < FirstNodes.size() ? FirstNodes[Block + 1] : unsigned(Proto.Instructions.size());
        Starts[Block] = unsigned(Code.size());
        for (unsigned Node = First; Node < End; ++Node)
            WriteInstruction(Proto.Instructions[Node]);

        const auto &Last = Proto.Instructions[End - 1];
        const bool IsFinished = Last.Op == Opcode::Return || IsJump(Last.Op) ||
                                (Last.Op == Opcode::LoadBoolean && Last.C) || IsGenericForPrepare(Last.Op);
        if (!IsFinished && End < Proto.Instructions.size())
            JumpTo(ThroughExtraJump(BlockAt[End]));
        for (auto [Island, Target] : std::exchange(Islands, {}))
        {
            Starts[Island] = unsigned(Code.size());
            JumpTo(Target);
        }
    }

    void WriteInstruction(const Instruction &Instr)
    {
        const unsigned Start = unsigned(Code.size());
        for (unsigned Pc = Instr.Pc; Pc < Instr.NextPc; ++Pc)
            Code.push_back(Proto.Code[Pc]);
        if (Instr.JumpTarget() < 0)
            return;
        const unsigned Target = BlockAt[unsigned(Proto.InstructionAt(unsigned(Instr.JumpTarget())))];
        if (Instr.Op == Opcode::LoadBoolean)
        {
            Code[Start] &= 0xffffffu;
            JumpTo(ThroughExtraJump(Target));
            return;
        }
        const bool IsFixed = IsLoopInstruction(Instr.Op);
        Jumps.emplace_back(Start, IsFixed ? Target : ThroughExtraJump(Target));
    }

    void SetJump(unsigned Pc, unsigned Target)
    {
        const int Offset = int(Target) - int(Pc) - 1;
        if (Offset != std::int16_t(Offset))
            throw std::runtime_error("A scrambled function is too long");
        std::uint32_t Word = Code[Pc];
        if (Opcode(Word & 255) == Opcode::JumpBack)
            Word = PlainJump();
        Code[Pc] = (Word & 0xffffu) | (std::uint32_t(Offset) << 16);
    }

    static constexpr unsigned None = ~0u;
    std::vector<std::pair<unsigned, unsigned>> Islands;
};
}

// Scrambling a whole file

std::string ScrambleBytecode(const std::string &Bytecode, std::uint32_t Seed, const ScrambleSettings &Settings)
{
    Options Reading;
    Reading.Encoding = OpcodeEncoding::Plain;
    const Chunk Parsed = ReadBytecode(Bytecode, Reading);
    constexpr unsigned ClassVersion = 100;
    if (Parsed.Version != ClassVersion && (Parsed.Version < 12 || Parsed.Version > 14))
        throw std::runtime_error("Scrambling this version of the bytecode is not supported");

    ByteReader Reader(Bytecode);
    Reader.ReadBytes(2);
    for (unsigned Count = Reader.ReadVarInt(); Count > 0; --Count)
        Reader.ReadBytes(Reader.ReadVarInt());
    if (Parsed.TypeVersion == 3)
        while (Reader.ReadByte() != 0)
            Reader.ReadVarInt();
    Reader.ReadVarInt();

    RandomNumbers Random(Seed);
    std::string Result = Bytecode.substr(0, Reader.Position());
    for (const auto &Proto : Parsed.Prototypes)
    {
        const unsigned Size = Reader.ReadVarInt();
        const std::size_t Start = Reader.Position();
        Reader.ReadBytes(Size);
        if (!Proto.Lines.empty())
            throw std::runtime_error("Only bytecode without debug information can be scrambled");

        const auto Code = FunctionScrambler(Proto, Random, Settings).Run();
        const std::size_t CountStart = Proto.CodeOffset - VarInt(Proto.Code.size()).size();
        const std::size_t CodeEnd = Proto.CodeOffset + Proto.Code.size() * sizeof(std::uint32_t);
        std::string Function = Bytecode.substr(Start, CountStart - Start) + VarInt(Code.size());
        Function[0] = char(Proto.StackSize + 1);
        Function.append(reinterpret_cast<const char *>(Code.data()), Code.size() * sizeof(std::uint32_t));
        Function += Bytecode.substr(CodeEnd, Start + Size - CodeEnd);
        Result += VarInt(Function.size()) + Function;
    }
    return Result + Bytecode.substr(Reader.Position());
}
}
