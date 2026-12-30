#include "ByteReader.hpp"
#include "CodeChecks.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <array>
#include <bit>

namespace Astra
{
// Types

namespace
{
constexpr unsigned FunctionType = 5;
constexpr unsigned LastSimpleType = 12;
constexpr unsigned AnyType = 15;
constexpr unsigned FirstNamedType = 64;
constexpr unsigned LastNamedType = 95;
constexpr unsigned OptionalBit = 128;

void CheckType(ByteReader &Reader)
{
    const unsigned Type = Reader.ReadByte() & ~OptionalBit;
    if (Type > LastSimpleType && Type != AnyType && (Type < FirstNamedType || Type > LastNamedType))
        Reader.Fail("unknown type");
}

void CheckFunctionType(ByteReader &Reader, unsigned Size, unsigned ParameterCount)
{
    if (!Size)
        return;
    if (Size != ParameterCount + 2 || Reader.ReadByte() != FunctionType || Reader.ReadByte() != ParameterCount)
        Reader.Fail("invalid function type");
    for (unsigned Parameter = 0; Parameter < ParameterCount; ++Parameter)
        CheckType(Reader);
}
}

void CheckTypeInformation(const Prototype &Proto, unsigned TypeVersion)
{
    if (Proto.TypeInformation.empty())
        return;
    ByteReader Reader(Proto.TypeInformation);
    if (TypeVersion == 1)
        CheckFunctionType(Reader, unsigned(Proto.TypeInformation.size()), Proto.ParameterCount);
    else
    {
        const unsigned FunctionSize = Reader.ReadVarInt();
        const unsigned UpvalueCount = Reader.ReadVarInt();
        const unsigned LocalCount = Reader.ReadVarInt();
        CheckFunctionType(Reader, FunctionSize, Proto.ParameterCount);
        if (UpvalueCount && UpvalueCount != Proto.UpvalueCount)
            Reader.Fail("invalid number of upvalue types");
        for (unsigned Index = 0; Index < UpvalueCount; ++Index)
            CheckType(Reader);
        for (unsigned Index = 0; Index < LocalCount; ++Index)
        {
            CheckType(Reader);
            const unsigned Register = Reader.ReadByte();
            const std::uint64_t Start = Reader.ReadVarInt();
            const std::uint64_t Length = Reader.ReadVarInt();
            if (Register >= Proto.StackSize || Start + Length > Proto.Code.size())
                Reader.Fail("invalid type of a variable");
        }
    }
    if (Reader.BytesLeft())
        Reader.Fail("type information is too long");
}

// Lines

void CheckLines(const Prototype &Proto)
{
    const std::vector<unsigned> &Lines = Proto.Lines;
    constexpr unsigned LargestOffset = 255;

    std::size_t Size = std::size_t(1) << 24;
    for (std::size_t Start = 0; Start < Lines.size(); Start += Size)
    {
        unsigned First = Lines[Start], Last = First;
        std::size_t End = Start;
        for (; End < std::min(Lines.size(), Start + Size); ++End)
        {
            First = std::min(First, Lines[End]);
            Last = std::max(Last, Lines[End]);
            if (Last - First > LargestOffset)
                break;
        }
        if (!First)
            throw Error("A line number is missing");
        if (End < std::min(Lines.size(), Start + Size))
            Size = std::bit_floor(End - Start);
    }
    if (!Lines.empty() && Size != std::size_t(1) << Proto.LineGroupShift)
        throw Error("Line numbers are not stored in the usual way");
}

// Variables

namespace
{
class VariableChecker
{
public:
    VariableChecker(const Chunk &Parsed, const Prototype &Proto) : Parsed(Parsed), Proto(Proto) {}

    void Check() const
    {
        CheckInstructionLines();
        if (Proto.Locals.empty())
            return;
        CheckRanges();
        CheckClosures();
    }

private:
    static constexpr std::size_t MostVisibleVariables = 512;

    const Chunk &Parsed;
    const Prototype &Proto;

    void CheckInstructionLines() const
    {
        if (Proto.Lines.empty())
            return;
        if (Proto.IsVararg && Parsed.Version >= 2 && Proto.Lines.front() != Proto.Line)
            throw Error("The function starts on another line");
        for (const Instruction &Instr : Proto.Instructions)
            for (unsigned Pc = Instr.Pc + 1; Pc < Instr.NextPc; ++Pc)
                if (Proto.Lines[Pc] != Proto.Lines[Instr.Pc])
                    throw Error("The instruction at PC " + std::to_string(Instr.Pc) + " has two lines");
    }

    void CheckRanges() const
    {
        std::array<unsigned, 256> FirstWrites;
        FirstWrites.fill(unsigned(Proto.Code.size()));
        std::fill_n(FirstWrites.begin(), Proto.ParameterCount, 0u);
        for (const Instruction &Instr : Proto.Instructions)
        {
            const bool IsLoop = Instr.Op == Opcode::GenericForLoop;
            const unsigned Start = IsLoop ? std::min(Instr.Pc, unsigned(Instr.JumpTarget())) : Instr.Pc;
            for (unsigned Register : WrittenRegisters(Instr, Proto))
                FirstWrites[Register] = std::min(FirstWrites[Register], Start);
        }

        auto IsBoundary = [&](unsigned Pc)
        {
            return Pc == Proto.Code.size() || Proto.InstructionAt(Pc) >= 0;
        };
        const bool HasClasses = Parsed.Version == 100;
        for (const DebugLocal &Variable : Proto.Locals)
        {
            if (!IsBoundary(Variable.StartPc) || !IsBoundary(Variable.EndPc))
                throw Error("A variable starts or ends inside of an instruction");
            if (FirstWrites[Variable.Register] > Variable.StartPc && !HasClasses)
                throw Error("The variable " + Variable.Name + " has no value");
        }
    }

    // Names of captured variables

    using VariableList = std::vector<const DebugLocal *>;

    void CheckClosures() const
    {
        VariableList Coming;
        for (const DebugLocal &Variable : Proto.Locals)
            Coming.push_back(&Variable);
        std::ranges::sort(Coming, {}, [](const DebugLocal *Variable) { return Variable->StartPc; });

        VariableList Visible;
        std::size_t Next = 0;
        for (const Instruction &Instr : Proto.Instructions)
        {
            if (Instr.Captures.empty())
                continue;
            for (; Next < Coming.size() && Coming[Next]->StartPc <= Instr.NextPc; ++Next)
                Visible.push_back(Coming[Next]);
            std::erase_if(Visible, [&](const DebugLocal *Variable) { return Variable->EndPc <= Instr.Pc; });
            if (Visible.size() > MostVisibleVariables)
                throw Error("Too many variables exist at the same time");
            CheckCaptures(Instr, Visible);
        }
    }

    void CheckCaptures(const Instruction &Closure, const VariableList &Visible) const
    {
        const unsigned Child = Closure.Op == Opcode::NewClosure ? Proto.Children[unsigned(Closure.D)]
                                                                : Proto.Constants[unsigned(Closure.D)].Index;
        const std::vector<std::string> &Names = Parsed.Prototypes[Child].UpvalueNames;
        for (std::size_t Upvalue = 0; Upvalue < Closure.Captures.size(); ++Upvalue)
            if (Names.empty() || !HasName(Closure.Captures[Upvalue], Names[Upvalue], Visible))
                throw Error("A captured variable has another name at PC " + std::to_string(Closure.Pc));
    }

    bool HasName(const Capture &Captured, const std::string &Name, const VariableList &Visible) const
    {
        if (Captured.Kind == CaptureKind::Upvalue)
            return !Proto.UpvalueNames.empty() && Proto.UpvalueNames[Captured.Index] == Name;

        bool HasVariable = false;
        for (const DebugLocal *Variable : Visible)
        {
            if (Variable->Register != Captured.Index)
                continue;
            if (Variable->Name == Name)
                return true;
            HasVariable = true;
        }
        return !HasVariable;
    }
};
}

void CheckVariables(const Chunk &Parsed, const Prototype &Proto)
{
    VariableChecker(Parsed, Proto).Check();
}
}
