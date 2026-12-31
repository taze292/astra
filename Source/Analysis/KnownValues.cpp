#include "KnownValues.hpp"

#include "RegisterUse.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace Astra
{
namespace
{
using Content = KnownValue::Content;

constexpr unsigned GroupSize = 64;
constexpr unsigned MaxCopySteps = 8;

bool IsPlain(const KnownValue &Value)
{
    return Value.IsNumber() || Value.IsText();
}

bool IsTableAccess(Opcode Op)
{
    return Op == Opcode::GetTable || Op == Opcode::GetTableString || Op == Opcode::GetTableNumber;
}

bool IsTableChange(Opcode Op)
{
    return Op == Opcode::SetTable || Op == Opcode::SetTableString || Op == Opcode::SetTableNumber;
}

bool IsSafeKey(const KnownValue &Key)
{
    return Key.IsText() || Key.Kind == Content::Boolean || Key.Kind == Content::AnyBoolean ||
           (Key.Kind == Content::Number && !std::isnan(Key.Number));
}
}

// Blocks to visit, the first one first

void BlockQueue::Reset(std::size_t BlockCount)
{
    Waiting.assign(BlockCount / GroupSize + 1, 0);
    FirstGroup = 0;
}

void BlockQueue::Add(unsigned Block)
{
    const std::size_t Group = Block / GroupSize;
    Waiting[Group] |= std::uint64_t(1) << (Block % GroupSize);
    FirstGroup = std::min(FirstGroup, Group);
}

unsigned BlockQueue::TakeFirst()
{
    while (FirstGroup < Waiting.size() && Waiting[FirstGroup] == 0)
        ++FirstGroup;
    if (FirstGroup == Waiting.size())
        return CodeBlock::None;
    std::uint64_t &Group = Waiting[FirstGroup];
    const auto Block = unsigned(FirstGroup * GroupSize) + unsigned(std::countr_zero(Group));
    Group &= Group - 1;
    return Block;
}

// Instructions that only calculate a value

bool HasPureTest(Opcode Op)
{
    return Op == Opcode::JumpIf || Op == Opcode::JumpIfNot ||
           (Op >= Opcode::JumpCompareNil && Op <= Opcode::JumpCompareString);
}

bool IsPureCalculation(const Instruction &Instr)
{
    switch (Instr.Op)
    {
    case Opcode::LoadNil:
    case Opcode::LoadBoolean:
    case Opcode::LoadNumber:
    case Opcode::LoadConstant:
    case Opcode::LoadConstantExtended:
    case Opcode::Move:
    case Opcode::Not:
        return true;
    default:
        return false;
    }
}

bool IsNumberCalculation(const Instruction &Instr)
{
    switch (Instr.Op)
    {
    case Opcode::Add:
    case Opcode::Subtract:
    case Opcode::Multiply:
    case Opcode::Modulo:
    case Opcode::Power:
    case Opcode::PowerConstant:
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::ModuloConstant:
    case Opcode::ConstantSubtract:
    case Opcode::Divide:
    case Opcode::FloorDivide:
    case Opcode::DivideConstant:
    case Opcode::FloorDivideConstant:
    case Opcode::ConstantDivide:
    case Opcode::Negate:
        return true;
    default:
        return false;
    }
}

bool IsAlwaysTrue(const Prototype &Proto, const CodeBlock &Block)
{
    if (Block.End - Block.First < 2)
        return false;
    const auto &Test = Proto.Instructions[Block.End - 1];
    const auto &Value = Proto.Instructions[Block.End - 2];
    return Test.Op == Opcode::JumpIfNot && Value.Op == Opcode::LoadBoolean && Value.A == Test.A && Value.B != 0;
}

// Finding them in the whole function

KnownValues::KnownValues(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
    : Proto(Proto), Blocks(Blocks), Budget(Budget), Registers(Proto.StackSize),
      RegisterGroups((Registers + GroupSize - 1) / GroupSize), TracksTests(Proto.HasUnusualLayout)
{
    for (const auto &Instr : Proto.Instructions)
        for (const auto &Taken : Instr.Captures)
            if (Taken.Kind == CaptureKind::Reference)
                Captured[Taken.Index] = true;
}

void KnownValues::Find()
{
    Starts.assign(Blocks.size() * Registers, {});
    Reached.assign(Blocks.size(), false);
    CanChange.assign(Blocks.size() * RegisterGroups, 0);
    Pending.Reset(Blocks.size());
    Reach(0, ValueList(Registers, {Content::Unknown}));
    for (unsigned Block = Pending.TakeFirst(); Block != CodeBlock::None; Block = Pending.TakeFirst())
        Visit(Block);
}

ValueList KnownValues::Before(unsigned Block) const
{
    const auto First = Starts.begin() + std::ptrdiff_t(std::size_t(Block) * Registers);
    return ValueList(First, First + Registers);
}

ValueList KnownValues::After(unsigned Block) const
{
    ValueList Values;
    Run(Block, Values);
    return Values;
}

void KnownValues::Run(unsigned Block, ValueList &Values) const
{
    const auto First = Starts.begin() + std::ptrdiff_t(std::size_t(Block) * Registers);
    Values.assign(First, First + Registers);
    for (unsigned Node = Blocks[Block].First; Node < Blocks[Block].End; ++Node)
        Execute(Proto.Instructions[Node], Values);
}

// Normal code keeps tests that only the type of a value decides

KnownValue KnownValues::Keep(const KnownValue &Value) const
{
    const bool IsHint = Value.Kind == Content::Truthy || Value.Kind == Content::Falsy ||
                        Value.Kind == Content::Function || Value.Kind == Content::Table ||
                        Value.Kind >= Content::NotNil;
    return IsHint && !TracksTests ? KnownValue{Content::Unknown} : Value;
}

// What a test tells about the values

bool KnownValues::CanLearn(unsigned Block) const
{
    const auto &Current = Blocks[Block];
    if (Current.IsEmpty() || Current.Target == CodeBlock::None)
        return false;
    const Opcode Op = Proto.Instructions[Current.End - 1].Op;
    return Op == Opcode::JumpCompareNumber || Op == Opcode::JumpIfEqual || Op == Opcode::JumpIfNotEqual ||
           (TracksTests && HasPureTest(Op));
}

void KnownValues::LearnValue(unsigned Block, unsigned Register, const KnownValue &Value, ValueList &Values) const
{
    if (Value.IsOwnTable())
        return;
    RegisterSet Changed;
    const unsigned First = Blocks[Block].First;
    const unsigned Test = Blocks[Block].End - 1;
    for (unsigned Node = Test; Node > First && Test - Node < MaxCopySteps; --Node)
    {
        const auto &Instr = Proto.Instructions[Node - 1];
        const auto Written = WrittenRegisters(Instr, Proto);
        if (std::ranges::find(Written, Register) == Written.end())
        {
            for (unsigned Other : Written)
                if (Other < Changed.size())
                    Changed.set(Other);
            continue;
        }
        if (Instr.Op == Opcode::Move && !Changed.test(Instr.B) && !Captured[Instr.B])
            Values[Instr.B] = Value;
        break;
    }
    if (TracksTests || !Captured[Register])
        Values[Register] = Value;
}

void KnownValues::Learn(unsigned Block, bool IsTaken, ValueList &Values) const
{
    if (!CanLearn(Block))
        return;
    const auto &Test = Proto.Instructions[Blocks[Block].End - 1];
    const bool IsEqual = IsTaken != ((Test.Aux >> 31) != 0);
    const KnownValue Left = Values[Test.A];
    auto LearnTest = [&](const KnownValue &Value)
    {
        if (IsEqual)
            LearnValue(Block, Test.A, Value, Values);
        else if (TracksTests && Left.Kind == Content::Unknown)
            LearnValue(Block, Test.A, Value.Opposite(), Values);
    };
    switch (Test.Op)
    {
    case Opcode::JumpIf:
    case Opcode::JumpIfNot:
        return LearnValue(Block, Test.A, Left.AfterTest(IsTaken == (Test.Op == Opcode::JumpIf)), Values);
    case Opcode::JumpCompareNil:
        if (IsEqual)
            LearnValue(Block, Test.A, {Content::Nil}, Values);
        else if (Left.Kind == Content::Falsy)
            LearnValue(Block, Test.A, KnownValue::FromBoolean(false), Values);
        else if (Left.Kind >= Content::NotBoolean)
            LearnValue(Block, Test.A, {Content::NotNil}, Values);
        return;
    case Opcode::JumpCompareBoolean:
        return LearnTest(KnownValue::FromBoolean((Test.Aux & 1) != 0));
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return LearnTest(KnownValue::FromConstant(Proto.Constants[Test.Aux & 0xffffff]));
    default:
        break;
    }
    if (IsTaken != (Test.Op == Opcode::JumpIfEqual))
        return;
    const KnownValue Right = Values[Test.Aux];
    auto IsUseful = [&](const KnownValue &Value)
    {
        return Value.Kind == Content::Number || (TracksTests && Value.IsKnown());
    };
    if (IsUseful(Right))
        LearnValue(Block, Test.A, Right, Values);
    else if (IsUseful(Left))
        LearnValue(Block, Test.Aux, Left, Values);
}

void KnownValues::Reach(unsigned Block, const ValueList &Values)
{
    if (Block == CodeBlock::None)
        return;
    Budget.Spend(1 + Registers);
    KnownValue *Start = Starts.data() + std::size_t(Block) * Registers;
    std::uint64_t *Groups = CanChange.data() + std::size_t(Block) * RegisterGroups;
    bool HasChanged = !Reached[Block];
    if (HasChanged)
    {
        Reached[Block] = true;
        std::ranges::copy(Values, Start);
        for (unsigned Register = 0; Register < Registers; ++Register)
            Groups[Register / GroupSize] |= std::uint64_t(Start[Register].Kind != Content::Unknown)
                                            << (Register % GroupSize);
        return Pending.Add(Block);
    }
    for (unsigned Group = 0; Group < RegisterGroups; ++Group)
        for (std::uint64_t Rest = Groups[Group]; Rest != 0; Rest &= Rest - 1)
        {
            const unsigned Bit = unsigned(std::countr_zero(Rest));
            const unsigned Register = Group * GroupSize + Bit;
            const KnownValue Joined = Keep(Join(Start[Register], Values[Register]));
            if (Start[Register] == Joined)
                continue;
            Start[Register] = Joined;
            if (Joined.Kind == Content::Unknown)
                Groups[Group] &= ~(std::uint64_t(1) << Bit);
            HasChanged = true;
        }
    if (HasChanged)
        Pending.Add(Block);
}

void KnownValues::Visit(unsigned Block)
{
    Run(Block, Latest);
    const auto Taken = FindResult(Block, Latest);
    const auto &Current = Blocks[Block];
    const bool HasLesson = CanLearn(Block);
    auto Follow = [&](unsigned Next, bool IsTaken)
    {
        if (!HasLesson)
            return Reach(Next, Latest);
        Learned = Latest;
        Learn(Block, IsTaken, Learned);
        Reach(Next, Learned);
    };
    if (!Taken || *Taken)
        Follow(Current.Target, true);
    if (!Taken || !*Taken)
        Follow(Current.Next, false);
}

// Tables that only one register holds

void KnownValues::Share(unsigned Register, ValueList &Values)
{
    if (Register < Values.size() && Values[Register].IsOwnTable())
        Values[Register] = {Content::Table};
}

void KnownValues::ShareRead(const Instruction &Instr, ValueList &Values) const
{
    if (!HasPureTest(Instr.Op) && Instr.Op != Opcode::CloseUpvalues)
        ForEachReadRegister(Instr, Registers, [&](unsigned Register) { Share(Register, Values); });
}

// What instructions and tests do with the values

KnownValue KnownValues::ChooseValue(const Instruction &Instr, const KnownValue &Left, const KnownValue &Right) const
{
    const bool IsAnd = Instr.Op == Opcode::And || Instr.Op == Opcode::AndConstant;
    const auto Truth = Left.Truth();
    if (Truth)
        return *Truth == IsAnd ? Right : Left;
    return Keep(Join(Left.AfterTest(!IsAnd), Right));
}

KnownValue KnownValues::FindValue(const Instruction &Instr, ValueList &Values) const
{
    auto ConstantAt = [&](unsigned Index)
    {
        return KnownValue::FromConstant(Proto.Constants[Index]);
    };
    switch (Instr.Op)
    {
    case Opcode::LoadNil:
        return {Content::Nil};
    case Opcode::LoadBoolean:
        return KnownValue::FromBoolean(Instr.B != 0);
    case Opcode::LoadNumber:
        return {Content::Number, double(Instr.D)};
    case Opcode::LoadConstant:
        return ConstantAt(unsigned(Instr.D));
    case Opcode::LoadConstantExtended:
        return ConstantAt(Instr.Aux);
    case Opcode::Move:
        Share(Instr.B, Values);
        return Values[Instr.B];
    case Opcode::Not:
        if (const auto Truth = Values[Instr.B].Truth())
            return KnownValue::FromBoolean(!*Truth);
        return {Content::AnyBoolean};
    case Opcode::Add:
    case Opcode::Subtract:
    case Opcode::Multiply:
    case Opcode::Modulo:
    case Opcode::Divide:
    case Opcode::FloorDivide:
    case Opcode::Power:
        ShareRead(Instr, Values);
        return Calculate(Instr.Op, Values[Instr.B], Values[Instr.C]);
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::ModuloConstant:
    case Opcode::DivideConstant:
    case Opcode::FloorDivideConstant:
    case Opcode::PowerConstant:
        ShareRead(Instr, Values);
        return Calculate(Instr.Op, Values[Instr.B], ConstantAt(Instr.C));
    case Opcode::ConstantSubtract:
    case Opcode::ConstantDivide:
        ShareRead(Instr, Values);
        return Calculate(Instr.Op, ConstantAt(Instr.B), Values[Instr.C]);
    case Opcode::Negate:
        ShareRead(Instr, Values);
        if (Values[Instr.B].Kind == Content::Number)
            return {Content::Number, -Values[Instr.B].Number};
        return {Values[Instr.B].IsNumber() ? Content::AnyNumber : Content::Unknown};
    case Opcode::Length:
        if (Values[Instr.B].Kind == Content::EmptyTable)
            return {Content::Number, 0};
        if (Values[Instr.B].Kind == Content::String)
            return {Content::Number, double(Values[Instr.B].Text->size())};
        return {Values[Instr.B].IsOwnTable() || Values[Instr.B].IsText() ? Content::AnyNumber : Content::Unknown};
    case Opcode::Concat:
        ShareRead(Instr, Values);
        return {CanSkip(Instr, Values) ? Content::AnyString : Content::Unknown};
    case Opcode::And:
    case Opcode::Or:
        ShareRead(Instr, Values);
        return ChooseValue(Instr, Values[Instr.B], Values[Instr.C]);
    case Opcode::AndConstant:
    case Opcode::OrConstant:
        ShareRead(Instr, Values);
        return ChooseValue(Instr, Values[Instr.B], ConstantAt(Instr.C));
    case Opcode::NewTable:
        return {Content::EmptyTable};
    case Opcode::DuplicateTable:
        return {Content::OwnTable};
    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
        ShareRead(Instr, Values);
        return Keep({Content::Function});
    case Opcode::GetTable:
    case Opcode::GetTableString:
    case Opcode::GetTableNumber:
        if (Values[Instr.B].Kind == Content::EmptyTable)
            return {Content::Nil};
        if (!Values[Instr.B].IsOwnTable())
            ShareRead(Instr, Values);
        return {Content::Unknown};
    case Opcode::NumericForPrepare:
    case Opcode::NumericForLoop:
        return {Content::AnyNumber};
    default:
        break;
    }

    const unsigned Table = IsTableChange(Instr.Op) ? Instr.B : Instr.A;
    const bool ChangesOwnTable =
        (IsTableChange(Instr.Op) || Instr.Op == Opcode::SetList) && Table < Registers && Values[Table].IsOwnTable();
    ShareRead(Instr, Values);
    if (ChangesOwnTable && !(IsTableChange(Instr.Op) && Instr.A == Table) &&
        !(Instr.Op == Opcode::SetTable && Instr.C == Table))
        Values[Table] = {Content::OwnTable};
    return {Content::Unknown};
}

void KnownValues::Execute(const Instruction &Instr, ValueList &Values) const
{
    const bool RunsOther = TracksTests && Captured.any() && CanRunOtherCode(Instr, Values);
    const KnownValue Result = FindValue(Instr, Values);
    for (unsigned Register : WrittenRegisters(Instr, Proto))
        if (Register < Registers)
            Values[Register] = Captured[Register] && !TracksTests ? KnownValue{Content::Unknown} : Result;
    if (Instr.Op == Opcode::NumericForPrepare)
        for (unsigned Register = Instr.A; Register < Instr.A + 2u; ++Register)
            if (Values[Register].Kind != Content::Number)
                Values[Register] = {Content::AnyNumber};
    if (RunsOther)
        for (unsigned Register = 0; Register < Registers; ++Register)
            if (Captured[Register])
                Values[Register] = {Content::Unknown};
}

// Calls and metamethods could change captured variables

bool KnownValues::CanRunOtherCode(const Instruction &Instr, const ValueList &Values) const
{
    switch (Instr.Op)
    {
    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
    case Opcode::CloseUpvalues:
    case Opcode::SetUpvalue:
    case Opcode::Return:
    case Opcode::Nop:
    case Opcode::PrepareVarargs:
    case Opcode::GetVarargs:
        return false;
    default:
        return !HasPureTest(Instr.Op) && !IsJump(Instr.Op) && !CanSkip(Instr, Values);
    }
}

bool KnownValues::CanSkip(const Instruction &Instr, const ValueList &Values) const
{
    auto ReadsOnly = [&](auto IsSafe)
    {
        return std::ranges::all_of(ReadRegisters(Instr, Proto),
                                   [&](unsigned Register) { return IsSafe(Values[Register]); });
    };
    switch (Instr.Op)
    {
    case Opcode::And:
    case Opcode::Or:
    case Opcode::AndConstant:
    case Opcode::OrConstant:
    case Opcode::NewTable:
    case Opcode::DuplicateTable:
    case Opcode::GetUpvalue:
        return true;
    case Opcode::Concat:
        return ReadsOnly(IsPlain);
    case Opcode::Length:
        return Values[Instr.B].IsOwnTable() || Values[Instr.B].IsText();
    case Opcode::SetTable:
        return Values[Instr.B].IsOwnTable() && IsSafeKey(Values[Instr.C]);
    case Opcode::SetList:
        return Instr.C != 0 && Values[Instr.A].IsOwnTable();
    default:
        break;
    }
    if (IsTableAccess(Instr.Op) || IsTableChange(Instr.Op))
        return Values[Instr.B].IsOwnTable();
    return IsPureCalculation(Instr) ||
           (IsNumberCalculation(Instr) && ReadsOnly([](const KnownValue &Value) { return Value.IsNumber(); }));
}

std::optional<bool> KnownValues::FindResult(unsigned Block, const ValueList &Values) const
{
    const auto &Current = Blocks[Block];
    if (Current.IsEmpty() || Current.Target == CodeBlock::None)
        return std::nullopt;
    const auto &Instr = Proto.Instructions[Current.End - 1];
    if (!IsConditionalJump(Instr.Op))
        return std::nullopt;

    const auto &Left = Values[Instr.A];
    const bool ComparesRegisters = Instr.Op >= Opcode::JumpIfEqual && Instr.Op <= Opcode::JumpIfNotLess;
    const unsigned Last = Current.End - 1;
    const bool TestsNewTable = Last > Current.First && Proto.Instructions[Last - 1].Op == Opcode::NewTable &&
                               Proto.Instructions[Last - 1].A == Instr.A && HasPureTest(Instr.Op);
    if (!TracksTests && !TestsNewTable && !(Left.IsKnown() && (!ComparesRegisters || Values[Instr.Aux].IsKnown())))
        return std::nullopt;

    std::optional<bool> Result;
    bool IsOpposite = false;
    switch (Instr.Op)
    {
    case Opcode::JumpIf:
    case Opcode::JumpIfNot:
        Result = Left.Truth();
        IsOpposite = Instr.Op == Opcode::JumpIfNot;
        break;
    case Opcode::JumpCompareNil:
        Result = AreEqual(Left, {Content::Nil});
        IsOpposite = (Instr.Aux >> 31) != 0;
        break;
    case Opcode::JumpCompareBoolean:
        Result = AreEqual(Left, KnownValue::FromBoolean((Instr.Aux & 1) != 0));
        IsOpposite = (Instr.Aux >> 31) != 0;
        break;
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        Result = AreEqual(Left, KnownValue::FromConstant(Proto.Constants[Instr.Aux & 0xffffff]));
        IsOpposite = (Instr.Aux >> 31) != 0;
        break;
    case Opcode::JumpIfEqual:
    case Opcode::JumpIfNotEqual:
        Result = AreEqual(Left, Values[Instr.Aux]);
        IsOpposite = Instr.Op == Opcode::JumpIfNotEqual;
        break;
    case Opcode::JumpIfLess:
    case Opcode::JumpIfNotLess:
        Result = IsLess(Left, Values[Instr.Aux], false);
        IsOpposite = Instr.Op == Opcode::JumpIfNotLess;
        break;
    case Opcode::JumpIfLessEqual:
    case Opcode::JumpIfNotLessEqual:
        Result = IsLess(Left, Values[Instr.Aux], true);
        IsOpposite = Instr.Op == Opcode::JumpIfNotLessEqual;
        break;
    default:
        break;
    }
    if (Result)
        *Result = *Result != IsOpposite;
    return Result;
}
}
