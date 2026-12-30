#include "KnownValues.hpp"

#include "RegisterUse.hpp"

#include <algorithm>
#include <cmath>

namespace Astra
{
namespace
{
using Content = KnownValue::Content;

KnownValue ValueOf(const Constant &Value)
{
    switch (Value.Kind)
    {
    case ConstantKind::Nil:
        return {Content::Nil};
    case ConstantKind::Boolean:
        return {Content::Boolean, Value.Index ? 1.0 : 0.0};
    case ConstantKind::Number:
        return {Content::Number, Value.Number};
    case ConstantKind::String:
        return {Content::String, 0, Value.Text};
    default:
        return {Content::Unknown};
    }
}

KnownValue Calculate(Opcode Op, const KnownValue &Left, const KnownValue &Right)
{
    if (Left.Kind != Content::Number || Right.Kind != Content::Number)
        return {Content::Unknown};
    const double A = Left.Number;
    const double B = Right.Number;
    switch (Op)
    {
    case Opcode::Add:
    case Opcode::AddConstant:
        return {Content::Number, A + B};
    case Opcode::Subtract:
    case Opcode::SubtractConstant:
    case Opcode::ConstantSubtract:
        return {Content::Number, A - B};
    case Opcode::Multiply:
    case Opcode::MultiplyConstant:
        return {Content::Number, A * B};
    case Opcode::Modulo:
    case Opcode::ModuloConstant:
        return {Content::Number, A - std::floor(A / B) * B};
    case Opcode::Divide:
    case Opcode::DivideConstant:
    case Opcode::ConstantDivide:
        return B == 0 ? KnownValue{Content::Unknown} : KnownValue{Content::Number, A / B};
    case Opcode::FloorDivide:
    case Opcode::FloorDivideConstant:
        return B == 0 ? KnownValue{Content::Unknown} : KnownValue{Content::Number, std::floor(A / B)};
    default:
        return {Content::Unknown};
    }
}
}

bool KnownValue::operator==(const KnownValue &Other) const
{
    return Kind == Other.Kind && Text == Other.Text &&
           (Number == Other.Number || (std::isnan(Number) && std::isnan(Other.Number)));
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

KnownValues::KnownValues(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget,
                         bool IsThorough)
    : Proto(Proto), Blocks(Blocks), Budget(Budget), Registers(Proto.StackSize), IsThorough(IsThorough),
      Captured(Registers)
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
    Reach(0, ValueList(Registers, {Content::Unknown}));
    while (!Pending.empty())
    {
        const unsigned Block = *Pending.begin();
        Pending.erase(Pending.begin());
        Visit(Block);
    }
}

ValueList KnownValues::Before(unsigned Block) const
{
    const auto First = Starts.begin() + std::ptrdiff_t(std::size_t(Block) * Registers);
    return ValueList(First, First + Registers);
}

ValueList KnownValues::After(unsigned Block) const
{
    ValueList Values = Before(Block);
    for (unsigned Node = Blocks[Block].First; Node < Blocks[Block].End; ++Node)
        Execute(Proto.Instructions[Node], Values);
    return Values;
}

void KnownValues::Learn(unsigned Block, bool IsTaken, ValueList &Values) const
{
    const auto &Current = Blocks[Block];
    if (!IsThorough || Current.IsEmpty() || Current.Target == CodeBlock::None)
        return;
    const auto &Test = Proto.Instructions[Current.End - 1];
    const bool IsInverted = (Test.Aux >> 31) != 0;
    if (Test.Op == Opcode::JumpCompareNumber && IsTaken != IsInverted && !Captured[Test.A])
        Values[Test.A] = ValueOf(Proto.Constants[Test.Aux & 0xffffff]);
    if ((Test.Op == Opcode::JumpIfEqual && IsTaken) || (Test.Op == Opcode::JumpIfNotEqual && !IsTaken))
    {
        const KnownValue Left = Values[Test.A];
        const KnownValue Right = Values[Test.Aux];
        if (Right.Kind == Content::Number && !Captured[Test.A])
            Values[Test.A] = Right;
        else if (Left.Kind == Content::Number && !Captured[Test.Aux])
            Values[Test.Aux] = Left;
    }
}

void KnownValues::Reach(unsigned Block, const ValueList &Values)
{
    if (Block == CodeBlock::None)
        return;
    Budget.Spend(1 + Registers);
    bool HasChanged = !Reached[Block];
    Reached[Block] = true;
    for (unsigned Register = 0; Register < Registers; ++Register)
    {
        auto &Known = Starts[std::size_t(Block) * Registers + Register];
        if (Known == Values[Register] || Known.Kind == Content::Unknown)
            continue;
        Known = Known.Kind == Content::NotReached ? Values[Register] : KnownValue{Content::Unknown};
        HasChanged = true;
    }
    if (HasChanged)
        Pending.insert(Block);
}

void KnownValues::Visit(unsigned Block)
{
    const auto Values = After(Block);
    const auto Taken = FindResult(Block, Values);
    const auto &Current = Blocks[Block];
    auto Follow = [&](unsigned Next, bool IsTaken)
    {
        ValueList Learned = Values;
        Learn(Block, IsTaken, Learned);
        Reach(Next, Learned);
    };
    if (!Taken || *Taken)
        Follow(Current.Target, true);
    if (!Taken || !*Taken)
        Follow(Current.Next, false);
}

// What instructions and tests do with them

void KnownValues::Execute(const Instruction &Instr, ValueList &Values) const
{
    KnownValue Result{Content::Unknown};
    switch (Instr.Op)
    {
    case Opcode::LoadNil:
        Result = {Content::Nil};
        break;
    case Opcode::LoadBoolean:
        Result = {Content::Boolean, Instr.B ? 1.0 : 0.0};
        break;
    case Opcode::LoadNumber:
        Result = {Content::Number, double(Instr.D)};
        break;
    case Opcode::LoadConstant:
        Result = ValueOf(Proto.Constants[unsigned(Instr.D)]);
        break;
    case Opcode::LoadConstantExtended:
        Result = ValueOf(Proto.Constants[Instr.Aux]);
        break;
    case Opcode::Move:
        Result = Values[Instr.B];
        break;
    case Opcode::Not:
        if (Values[Instr.B].IsKnown())
            Result = {Content::Boolean, Values[Instr.B].IsTrue() ? 0.0 : 1.0};
        break;
    case Opcode::Add:
    case Opcode::Subtract:
    case Opcode::Multiply:
    case Opcode::Modulo:
        Result = Calculate(Instr.Op, Values[Instr.B], Values[Instr.C]);
        break;
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::ModuloConstant:
        Result = Calculate(Instr.Op, Values[Instr.B], ValueOf(Proto.Constants[Instr.C]));
        break;
    case Opcode::ConstantSubtract:
        Result = Calculate(Instr.Op, ValueOf(Proto.Constants[Instr.B]), Values[Instr.C]);
        break;
    case Opcode::Divide:
    case Opcode::FloorDivide:
        if (IsThorough)
            Result = Calculate(Instr.Op, Values[Instr.B], Values[Instr.C]);
        break;
    case Opcode::DivideConstant:
    case Opcode::FloorDivideConstant:
        if (IsThorough)
            Result = Calculate(Instr.Op, Values[Instr.B], ValueOf(Proto.Constants[Instr.C]));
        break;
    case Opcode::ConstantDivide:
        if (IsThorough)
            Result = Calculate(Instr.Op, ValueOf(Proto.Constants[Instr.B]), Values[Instr.C]);
        break;
    case Opcode::Negate:
        if (IsThorough && Values[Instr.B].Kind == Content::Number)
            Result = {Content::Number, -Values[Instr.B].Number};
        break;
    default:
        break;
    }
    for (unsigned Register : WrittenRegisters(Instr, Proto))
        if (Register < Registers)
            Values[Register] = Captured[Register] ? KnownValue{Content::Unknown} : Result;
}

bool KnownValues::CanSkip(const Instruction &Instr, const ValueList &Values) const
{
    return IsPureCalculation(Instr) ||
           (IsNumberCalculation(Instr) && std::ranges::all_of(ReadRegisters(Instr, Proto), [&](unsigned Register)
                                                              { return Values[Register].Kind == Content::Number; }));
}

std::optional<bool> KnownValues::FindResult(unsigned Block, const ValueList &Values) const
{
    const auto &Current = Blocks[Block];
    if (Current.IsEmpty() || Current.Target == CodeBlock::None)
        return std::nullopt;
    const auto &Instr = Proto.Instructions[Current.End - 1];
    if (!IsConditionalJump(Instr.Op) || !Values[Instr.A].IsKnown())
        return std::nullopt;

    const auto &Left = Values[Instr.A];
    const bool IsInverted = (Instr.Aux >> 31) != 0;
    switch (Instr.Op)
    {
    case Opcode::JumpIf:
        return Left.IsTrue();
    case Opcode::JumpIfNot:
        return !Left.IsTrue();
    case Opcode::JumpCompareNil:
        return (Left.Kind == Content::Nil) != IsInverted;
    case Opcode::JumpCompareBoolean:
        return Left.IsEqualTo({Content::Boolean, (Instr.Aux & 1) ? 1.0 : 0.0}) != IsInverted;
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return Left.IsEqualTo(ValueOf(Proto.Constants[Instr.Aux & 0xffffff])) != IsInverted;
    default:
        break;
    }

    const auto &Right = Values[Instr.Aux];
    if (!Right.IsKnown())
        return std::nullopt;
    if (Instr.Op == Opcode::JumpIfEqual || Instr.Op == Opcode::JumpIfNotEqual)
        return Left.IsEqualTo(Right) == (Instr.Op == Opcode::JumpIfEqual);
    if (Left.Kind != Content::Number || Right.Kind != Content::Number)
        return std::nullopt;
    switch (Instr.Op)
    {
    case Opcode::JumpIfLess:
        return Left.Number < Right.Number;
    case Opcode::JumpIfNotLess:
        return !(Left.Number < Right.Number);
    case Opcode::JumpIfLessEqual:
        return Left.Number <= Right.Number;
    case Opcode::JumpIfNotLessEqual:
        return !(Left.Number <= Right.Number);
    default:
        return std::nullopt;
    }
}
}
