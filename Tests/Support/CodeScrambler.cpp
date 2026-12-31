#include "CodeScrambler.hpp"

#include "ByteReader.hpp"
#include "Bytecode.hpp"

#include <algorithm>
#include <iterator>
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
using Words = std::vector<std::uint32_t>;

constexpr unsigned None = ~0u;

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

std::uint32_t Word(Opcode Op, unsigned A, unsigned B = 0, unsigned C = 0)
{
    return std::uint32_t(Op) | (A << 8) | (B << 16) | (C << 24);
}

std::uint32_t WordWithNumber(Opcode Op, unsigned A, int D)
{
    return std::uint32_t(Op) | (A << 8) | (std::uint32_t(D) << 16);
}

void Append(Words &List, const Words &Added)
{
    List.insert(List.end(), Added.begin(), Added.end());
}

// Jumps with their opposite

Opcode OppositeJump(Opcode Op)
{
    const std::pair<Opcode, Opcode> Pairs[] = {
        {Opcode::JumpIf, Opcode::JumpIfNot},
        {Opcode::JumpIfEqual, Opcode::JumpIfNotEqual},
        {Opcode::JumpIfLess, Opcode::JumpIfNotLess},
        {Opcode::JumpIfLessEqual, Opcode::JumpIfNotLessEqual},
    };
    for (auto [First, Second] : Pairs)
    {
        if (Op == First)
            return Second;
        if (Op == Second)
            return First;
    }
    return Op;
}

bool ComparesWithConstant(Opcode Op)
{
    return Op >= Opcode::JumpCompareNil && Op <= Opcode::JumpCompareString;
}

Words OppositeTest(Words Test)
{
    const auto Op = Opcode(Test[0] & 255);
    if (ComparesWithConstant(Op))
        Test[1] ^= 1u << 31;
    else
        Test[0] = (Test[0] & ~255u) | std::uint32_t(OppositeJump(Op));
    return Test;
}

// One function as a graph of blocks

struct Block
{
    Words Code;
    Words Test;
    unsigned Target = None;
    unsigned Next = None;
    bool IsAdded = false;

    bool IsBranch() const
    {
        return !Test.empty() && IsConditionalJump(Opcode(Test[0] & 255));
    }

    bool IsLoopTail() const
    {
        return !Test.empty() &&
               (Opcode(Test[0] & 255) == Opcode::NumericForLoop || Opcode(Test[0] & 255) == Opcode::GenericForLoop);
    }

    bool HasFixedTarget() const
    {
        return !Test.empty() && IsGenericForPrepare(Opcode(Test[0] & 255));
    }
};

class FunctionScrambler
{
public:
    FunctionScrambler(const Prototype &Proto, RandomNumbers &Random, const ScrambleSettings &Settings)
        : Proto(Proto), Random(Random), Settings(Settings), Scratch(Proto.StackSize)
    {
    }

    static constexpr unsigned ScratchRegisters = 3;

    Words Run()
    {
        ReadBlocks();
        CopyBlocks();
        AddUnusedValues();
        InvertTests();
        RepeatTests();
        AddDeadJumps();
        AddExtraJumps();
        AddUnreachableBlocks();
        ChooseOrder();
        return WriteBlocks();
    }

private:
    const Prototype &Proto;
    RandomNumbers &Random;
    const ScrambleSettings &Settings;
    const unsigned Scratch;

    std::vector<Block> Blocks;
    std::vector<unsigned> Order;

    // Reading the original code

    std::vector<bool> FindInseparable() const
    {
        const auto &Instructions = Proto.Instructions;
        std::vector<bool> IsInseparable(Instructions.size() + 1);
        bool IsOpen = false;
        unsigned FastCallEnd = 0;
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            const auto &Instr = Instructions[Node];
            IsInseparable[Node] = IsInseparable[Node] || IsOpen || Instr.Pc < FastCallEnd;
            const bool HasOpenArguments = ((IsCall(Instr.Op) || Instr.Op == Opcode::Return) && Instr.B == 0) ||
                                          (Instr.Op == Opcode::SetList && Instr.C == 0);
            const bool HasOpenResults =
                (IsCall(Instr.Op) && Instr.C == 0) || (Instr.Op == Opcode::GetVarargs && Instr.B == 0);
            IsOpen = HasOpenResults || (IsOpen && !HasOpenArguments);
            if (IsFastCall(Instr.Op))
                FastCallEnd = Instr.Pc + Instr.C + 3;
            if (Instr.Op == Opcode::NameCall || Instr.Op == Opcode::NameCallUserdata ||
                Instr.Op == Opcode::PrepareVarargs)
                IsInseparable[Node + 1] = true;
        }
        return IsInseparable;
    }

    void ReadBlocks()
    {
        const auto &Instructions = Proto.Instructions;
        const auto IsInseparable = FindInseparable();
        std::vector<bool> StartsBlock(Instructions.size() + 1);
        StartsBlock[0] = true;
        auto TargetNode = [&](const Instruction &Instr)
        {
            return unsigned(Proto.InstructionAt(unsigned(Instr.JumpTarget())));
        };
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            const auto &Instr = Instructions[Node];
            if (Instr.Op == Opcode::ComparePrototype)
                throw std::runtime_error("This function cannot be scrambled");
            if (Instr.JumpTarget() >= 0)
                StartsBlock[TargetNode(Instr)] = true;
            if (Instr.JumpTarget() >= 0 || Instr.Op == Opcode::Return)
                StartsBlock[Node + 1] = true;
            if (Node > 0 && !IsInseparable[Node] && Settings.SplitBlocks && Random.Chance(Settings.SplitBlocks))
                StartsBlock[Node] = true;
        }

        std::vector<unsigned> BlockAt;
        unsigned Count = 0;
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            Count += StartsBlock[Node];
            BlockAt.push_back(Count - 1);
        }
        Blocks.resize(Count);
        for (unsigned Node = 0; Node < Instructions.size(); ++Node)
        {
            const auto &Instr = Instructions[Node];
            auto &Current = Blocks[BlockAt[Node]];
            Words Text(Proto.Code.begin() + Instr.Pc, Proto.Code.begin() + Instr.NextPc);
            const unsigned Target = Instr.JumpTarget() < 0 ? None : BlockAt[TargetNode(Instr)];
            if (IsJump(Instr.Op))
                Current.Next = Target;
            else if (Instr.Op == Opcode::LoadBoolean && Instr.C)
            {
                Text[0] &= 0xffffffu;
                Append(Current.Code, Text);
                Current.Next = Target;
            }
            else if (Target != None)
            {
                Current.Test = std::move(Text);
                Current.Target = Target;
                if (!Current.HasFixedTarget())
                    Current.Next = BlockAt[Node + 1];
            }
            else
            {
                Append(Current.Code, Text);
                if (Instr.Op != Opcode::Return && StartsBlock[Node + 1])
                    Current.Next = BlockAt[Node + 1];
            }
        }
    }

    // Copying blocks, which gives loops a second entry when the copy is only used by some of the jumps

    void CopyBlocks()
    {
        const auto Count = unsigned(Blocks.size());
        for (unsigned Index = 1; Index < Count; ++Index)
        {
            const bool IsLoop = Blocks[Index].IsLoopTail() || Blocks[Index].HasFixedTarget() ||
                                (!Blocks[Index].Test.empty() && !Blocks[Index].IsBranch());
            const unsigned Percent = IsLoop ? Settings.CopiedLoopTests : Settings.CopiedBlocks;
            if (!Percent || !Random.Chance(Percent))
                continue;
            const auto Copy = unsigned(Blocks.size());
            bool IsUsed = false;
            for (auto &Other : Blocks)
                for (auto Slot : {&Block::Target, &Block::Next})
                    if (Other.*Slot == Index && Random.Chance(50))
                    {
                        Other.*Slot = Copy;
                        IsUsed = true;
                    }
            if (IsUsed)
                Blocks.push_back(Block(Blocks[Index]));
        }
    }

    // Values that nothing uses

    int Marker(unsigned First)
    {
        return int(First + Random.Below(AddedNumbers::Count));
    }

    Words LoadMarker(unsigned Register, unsigned First)
    {
        return {WordWithNumber(Opcode::LoadNumber, Register, Marker(First))};
    }

    Words MakeUnusedValue()
    {
        const unsigned First = Scratch;
        const unsigned Second = Scratch + 1;
        Words Code = LoadMarker(First, AddedNumbers::UnusedValue);
        switch (Random.Below(8))
        {
        case 0:
            break;
        case 1:
            Append(Code, LoadMarker(Second, AddedNumbers::UnusedValue));
            Code.push_back(Word(Opcode::Multiply, First, First, Second));
            Code.push_back(Word(Opcode::Subtract, First, First, Second));
            break;
        case 2:
            Append(Code, LoadMarker(Second, AddedNumbers::UnusedValue));
            Code.push_back(Word(Opcode::Concat, First, First, Second));
            break;
        case 3:
            Code.push_back(Word(Opcode::Power, First, First, First));
            Code.push_back(Word(Opcode::Negate, Second, First));
            break;
        case 4:
            Append(Code, {Word(Opcode::NewTable, Second), 0});
            Code.push_back(Word(Opcode::SetTableNumber, First, Second, 0));
            Code.push_back(Word(Opcode::Length, Second, Second));
            break;
        case 5:
            Append(Code, {Word(Opcode::NewTable, Second), 0});
            Code.push_back(Word(Opcode::GetTable, First, Second, First));
            break;
        case 6:
            Code.push_back(Word(Opcode::Not, Second, First));
            Code.push_back(Word(Opcode::And, First, First, Second));
            break;
        default:
            Code.push_back(Word(Opcode::Divide, Second, First, First));
            Code.push_back(Word(Opcode::FloorDivide, Second, Second, First));
            Code.push_back(Word(Opcode::Modulo, Second, Second, First));
            break;
        }
        return Code;
    }

    bool CanChangeStart(unsigned Index) const
    {
        const bool IsGenericTail =
            !Blocks[Index].Test.empty() && Opcode(Blocks[Index].Test[0] & 255) == Opcode::GenericForLoop;
        return Index != 0 && !IsGenericTail;
    }

    void AddUnusedValues()
    {
        if (!Settings.UnusedValues)
            return;
        for (unsigned Index = 0; Index < Blocks.size(); ++Index)
            if (CanChangeStart(Index) && Random.Chance(Settings.UnusedValues))
            {
                Words Code = MakeUnusedValue();
                Append(Code, Blocks[Index].Code);
                Blocks[Index].Code = std::move(Code);
            }
    }

    // Branches

    void InvertTests()
    {
        if (!Settings.InvertedTests)
            return;
        for (auto &Current : Blocks)
            if (Current.IsBranch() && Random.Chance(Settings.InvertedTests))
            {
                Current.Test = OppositeTest(Current.Test);
                std::swap(Current.Target, Current.Next);
            }
    }

    static bool IsRepeatable(const Block &Current)
    {
        if (!Current.IsBranch())
            return false;
        const auto Op = Opcode(Current.Test[0] & 255);
        return Op == Opcode::JumpIf || Op == Opcode::JumpIfNot || ComparesWithConstant(Op);
    }

    void RepeatTests()
    {
        if (!Settings.RepeatedTests)
            return;
        const auto Count = unsigned(Blocks.size());
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            if (!IsRepeatable(Blocks[Index]) || !Random.Chance(Settings.RepeatedTests))
                continue;
            const bool IsTaken = Random.Chance(50);
            const auto Slot = IsTaken ? &Block::Target : &Block::Next;
            Block Again;
            Again.IsAdded = true;
            Again.Test = Blocks[Index].Test;
            Again.Target = Again.Next = RandomDeadEnd();
            (IsTaken ? Again.Target : Again.Next) = Blocks[Index].*Slot;
            Blocks[Index].*Slot = unsigned(Blocks.size());
            Blocks.push_back(std::move(Again));
        }
    }

    // Branches that always go the same way

    struct KnownTest
    {
        Words Code;
        Words Test;
        bool IsTaken;
    };

    KnownTest MakeKnownTest()
    {
        const unsigned First = Scratch;
        const unsigned Second = Scratch + 1;
        const bool IsTrue = Random.Chance(50);
        auto Load = [&](unsigned Register, int Number)
        {
            return WordWithNumber(Opcode::LoadNumber, Register, Number);
        };
        const int Small = Marker(AddedNumbers::Test);
        const int Large = Small + 1 + int(Random.Below(100));
        auto Compare = [&](Opcode Op, unsigned Left, unsigned Right)
        {
            return Words{Word(Op, Left), Right};
        };
        switch (Random.Below(12))
        {
        case 0:
            return {{Word(Opcode::LoadBoolean, First, IsTrue)}, {Word(Opcode::JumpIf, First)}, IsTrue};
        case 1:
            return {{Word(Opcode::LoadBoolean, First, IsTrue)}, {Word(Opcode::JumpCompareBoolean, First), 1}, IsTrue};
        case 2:
            return {
                {Word(Opcode::LoadNil, First)}, {Word(Opcode::JumpCompareNil, First), IsTrue ? 0 : 1u << 31}, IsTrue};
        case 3:
            return {{Load(First, Small)}, {Word(Opcode::JumpIfNotEqual, First), First}, false};
        case 4:
            return {{Load(First, Small), Load(Second, Large)}, Compare(Opcode::JumpIfLess, First, Second), true};
        case 5:
            return {{Load(First, Small), Load(Second, Large)}, Compare(Opcode::JumpIfLessEqual, Second, First), false};
        case 6:
            return {{Load(First, Small), Load(Second, Large)}, Compare(Opcode::JumpIfNotEqual, First, Second), true};
        case 7:
            return {{Load(First, Small), Load(Second, Large), Word(Opcode::Multiply, First, First, Second),
                     Word(Opcode::Modulo, First, First, Second), Load(Second, 1)},
                    Compare(Opcode::JumpIfLess, First, Second),
                    true};
        case 8:
            return {{Load(First, Small), Load(Second, 2), Word(Opcode::Power, First, First, Second), Load(Second, 0)},
                    Compare(Opcode::JumpIfNotLess, Second, First),
                    false};
        case 9:
            return {{Word(Opcode::NewTable, First), 0}, {Word(Opcode::JumpIfNot, First)}, false};
        case 10:
            return {{Word(Opcode::NewTable, First), 0, Word(Opcode::Length, First, First), Load(Second, Small)},
                    Compare(Opcode::JumpIfLess, First, Second),
                    true};
        default:
            return {{Load(First, Small), Word(Opcode::LoadBoolean, Second, IsTrue),
                     Word(Opcode::And, First, Second, First)},
                    {Word(Opcode::JumpIf, First)},
                    IsTrue};
        }
    }

    // Where a branch goes that never runs

    unsigned RandomDeadEnd()
    {
        if (!Settings.UnreachableBlocks || !Random.Chance(Settings.UnreachableBlocks))
            return Random.Below(unsigned(Blocks.size()));
        return AddUnreachableBlock();
    }

    unsigned AddUnreachableBlock()
    {
        const auto Count = unsigned(Blocks.size());
        Block Added;
        Added.IsAdded = true;
        const unsigned First = Scratch;
        if (Random.Chance(50))
        {
            const auto &Copied = Blocks[Random.Below(Count)];
            Added.Code = Copied.Code;
            Added.Test = Copied.Test;
            Added.Target = Copied.Target;
            Added.Next = Copied.Next;
            if (Added.Next != None && Random.Chance(50))
                Added.Next = Random.Below(Count);
            if (Copied.IsBranch() && Random.Chance(50))
                Added.Target = Random.Below(Count);
        }
        else
        {
            Added.Code = LoadMarker(First, AddedNumbers::Unreachable);
            Added.Code.push_back(Word(Opcode::GetTable, First, First, First));
            const unsigned Kind = Random.Below(4);
            if (Kind == 0)
                Added.Code.push_back(Word(Opcode::Return, First, 2));
            else
                Added.Next = Random.Below(Count + 1);
            if (Kind == 1)
            {
                Added.Test = {Word(Opcode::JumpIf, First)};
                Added.Target = Random.Below(Count + 1);
            }
        }
        Blocks.push_back(std::move(Added));
        return Count;
    }

    void AddUnreachableBlocks()
    {
        if (!Settings.UnreachableBlocks)
            return;
        const auto Count = unsigned(Blocks.size());
        for (unsigned Index = 0; Index < Count; ++Index)
            if (Random.Chance(Settings.UnreachableBlocks / 3))
                AddUnreachableBlock();
    }

    void AddDeadJumps()
    {
        if (!Settings.DeadJumps)
            return;
        const auto Count = unsigned(Blocks.size());
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            for (auto Slot : {&Block::Target, &Block::Next})
            {
                if (Blocks[Index].*Slot == None || (Slot == &Block::Target && Blocks[Index].HasFixedTarget()) ||
                    Blocks[Index].IsAdded || !Random.Chance(Settings.DeadJumps))
                    continue;
                auto Known = MakeKnownTest();
                Block Added;
                Added.IsAdded = true;
                Added.Code = std::move(Known.Code);
                Added.Test = std::move(Known.Test);
                Added.Target = Added.Next = RandomDeadEnd();
                (Known.IsTaken ? Added.Target : Added.Next) = Blocks[Index].*Slot;
                Blocks[Index].*Slot = unsigned(Blocks.size());
                Blocks.push_back(std::move(Added));
            }
        }
    }

    void AddExtraJumps()
    {
        if (!Settings.ExtraJumps)
            return;
        const auto Count = unsigned(Blocks.size());
        for (unsigned Index = 0; Index < Count; ++Index)
            for (auto Slot : {&Block::Target, &Block::Next})
            {
                if (Blocks[Index].*Slot == None || (Slot == &Block::Target && Blocks[Index].HasFixedTarget()) ||
                    !Random.Chance(Settings.ExtraJumps))
                    continue;
                Block Added;
                Added.IsAdded = true;
                Added.Next = Blocks[Index].*Slot;
                Blocks[Index].*Slot = unsigned(Blocks.size());
                Blocks.push_back(std::move(Added));
            }
    }

    // Writing the new code

    void ChooseOrder()
    {
        Order.resize(Blocks.size());
        std::iota(Order.begin(), Order.end(), 0u);
        if (Settings.MoveBlocks)
            for (std::size_t Index = Order.size(); Index-- > 2;)
                std::swap(Order[Index], Order[1 + Random.Below(unsigned(Index))]);
    }

    Words WriteBlocks()
    {
        Words Code;
        std::vector<unsigned> Starts(Blocks.size());
        std::vector<std::pair<unsigned, unsigned>> Jumps;
        for (std::size_t Position = 0; Position < Order.size(); ++Position)
        {
            const auto &Current = Blocks[Order[Position]];
            Starts[Order[Position]] = unsigned(Code.size());
            Append(Code, Current.Code);
            if (!Current.Test.empty())
            {
                Jumps.emplace_back(unsigned(Code.size()), Current.Target);
                Append(Code, Current.Test);
            }
            const bool IsFollowing = Position + 1 < Order.size() && Order[Position + 1] == Current.Next;
            if (Current.Next == None || (IsFollowing && Random.Chance(50)))
                continue;
            Jumps.emplace_back(unsigned(Code.size()), Current.Next);
            Code.push_back(Word(Opcode::Jump, 0));
        }
        for (auto [Pc, Target] : Jumps)
            SetJump(Code, Pc, Starts[Target]);
        return Code;
    }

    void SetJump(Words &Code, unsigned Pc, unsigned Target)
    {
        const int Offset = int(Target) - int(Pc) - 1;
        if (Offset != std::int16_t(Offset))
            throw std::runtime_error("A scrambled function is too long");
        std::uint32_t Jump = Code[Pc];
        if (Opcode(Jump & 255) == Opcode::Jump && Offset < 0 && Random.Chance(50))
            Jump = Word(Opcode::JumpBack, 0);
        Code[Pc] = (Jump & 0xffffu) | (std::uint32_t(Offset) << 16);
    }
};
}

// Scrambling a whole file

std::string ScrambleBytecode(const std::string &Bytecode, std::uint32_t Seed, const ScrambleSettings &Settings)
{
    Options Reading;
    Reading.Encoding = OpcodeEncoding::Plain;
    Reading.StrictChecks = false;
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
        if (Proto.StackSize + FunctionScrambler::ScratchRegisters > 250)
            throw std::runtime_error("A function uses too many registers");

        const auto Code = FunctionScrambler(Proto, Random, Settings).Run();
        const std::size_t CountStart = Proto.CodeOffset - VarInt(Proto.Code.size()).size();
        const std::size_t CodeEnd = Proto.CodeOffset + Proto.Code.size() * sizeof(std::uint32_t);
        std::string Function = Bytecode.substr(Start, CountStart - Start) + VarInt(Code.size());
        Function[0] = char(Proto.StackSize + FunctionScrambler::ScratchRegisters);
        Function.append(reinterpret_cast<const char *>(Code.data()), Code.size() * sizeof(std::uint32_t));
        Function += Bytecode.substr(CodeEnd, Start + Size - CodeEnd);
        Result += VarInt(Function.size()) + Function;
    }
    return Result + Bytecode.substr(Reader.Position());
}

// Kinds of changes

std::vector<ScrambleKind> MakeScrambleKinds()
{
    std::vector<ScrambleKind> Kinds(10);
    Kinds[0] = {"moved", {.MoveBlocks = true, .ExtraJumps = 30, .SplitBlocks = 15, .InvertedTests = 50}};
    Kinds[1] = {"entries", {.MoveBlocks = false, .CopiedBlocks = 25}};
    Kinds[2] = {"loops", {.MoveBlocks = true, .SplitBlocks = 10, .CopiedBlocks = 20, .CopiedLoopTests = 30}};
    Kinds[3] = {"dead", {.MoveBlocks = false, .DeadJumps = 30}};
    Kinds[4] = {"unreachable", {.MoveBlocks = false, .DeadJumps = 25, .SplitBlocks = 10, .UnreachableBlocks = 90}};
    Kinds[5] = {"repeated", {.MoveBlocks = false, .RepeatedTests = 60}};
    Kinds[6] = {"unused", {.MoveBlocks = false, .UnusedValues = 40}};
    Kinds[7] = {"light",
                {.MoveBlocks = true, .ExtraJumps = 10, .DeadJumps = 8, .SplitBlocks = 5, .UnreachableBlocks = 50}};
    Kinds[8] = {"everything",
                {.MoveBlocks = true,
                 .ExtraJumps = 20,
                 .DeadJumps = 20,
                 .SplitBlocks = 15,
                 .InvertedTests = 50,
                 .UnreachableBlocks = 60,
                 .RepeatedTests = 20,
                 .CopiedBlocks = 12,
                 .CopiedLoopTests = 10,
                 .UnusedValues = 10}};
    Kinds[9] = {"plain", {}};
    return Kinds;
}

bool HasAddedNumber(const std::string &Source, unsigned First)
{
    for (std::size_t Start = 0; Start < Source.size(); ++Start)
    {
        if (Source[Start] < '0' || Source[Start] > '9')
            continue;
        std::size_t End = Start;
        while (End < Source.size() && Source[End] >= '0' && Source[End] <= '9')
            ++End;
        if (End - Start == 5)
        {
            const unsigned Number = unsigned(std::stoul(Source.substr(Start, 5)));
            if (Number >= First && Number < First + AddedNumbers::Count + 101)
                return true;
        }
        Start = End;
    }
    return false;
}
}
