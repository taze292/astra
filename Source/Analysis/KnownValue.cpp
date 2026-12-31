#include "KnownValue.hpp"

#include <cmath>
#include <cstring>

namespace Astra
{
namespace
{
using Content = KnownValue::Content;

Content TypeOf(Content Kind)
{
    switch (Kind)
    {
    case Content::Boolean:
        return Content::AnyBoolean;
    case Content::Number:
        return Content::AnyNumber;
    case Content::String:
        return Content::AnyString;
    case Content::EmptyTable:
    case Content::OwnTable:
        return Content::Table;
    default:
        return Kind;
    }
}

bool HasType(Content Kind)
{
    return Kind != Content::NotReached && Kind < Content::Truthy;
}

bool CanBeNil(Content Kind)
{
    return Kind == Content::Nil || Kind == Content::Falsy || Kind >= Content::NotBoolean;
}

double Power(double Base, double Exponent)
{
    if (Exponent == 2)
        return Base * Base;
    if (Exponent == 0.5)
        return std::sqrt(Base);
    if (Exponent == 3)
        return Base * Base * Base;
    return std::pow(Base, Exponent);
}
}

KnownValue KnownValue::FromConstant(const Constant &Value)
{
    switch (Value.Kind)
    {
    case ConstantKind::Nil:
        return {Content::Nil};
    case ConstantKind::Boolean:
        return FromBoolean(Value.Index != 0);
    case ConstantKind::Number:
        return {Content::Number, Value.Number};
    case ConstantKind::String:
        return KnownValue(Value.Text);
    default:
        return {Content::Unknown};
    }
}

bool KnownValue::operator==(const KnownValue &Other) const
{
    static_assert(sizeof(KnownValue) == 2 * sizeof(std::uint64_t));
    return std::memcmp(this, &Other, sizeof(KnownValue)) == 0 || IsEqualTo(Other) ||
           (Kind == Content::Number && Other.Kind == Content::Number && std::isnan(Number) && std::isnan(Other.Number));
}

bool KnownValue::IsEqualTo(const KnownValue &Other) const
{
    return Kind == Other.Kind &&
           (Kind == Content::String || Kind == Content::NotString ? *Text == *Other.Text : Number == Other.Number);
}

// Tests

std::optional<bool> KnownValue::Truth() const
{
    switch (Kind)
    {
    case Content::NotReached:
    case Content::AnyBoolean:
    case Content::NotNil:
    case Content::NotBoolean:
    case Content::NotNumber:
    case Content::NotString:
    case Content::Unknown:
        return std::nullopt;
    case Content::Nil:
    case Content::Falsy:
        return false;
    case Content::Boolean:
        return Number != 0;
    default:
        return true;
    }
}

KnownValue KnownValue::AfterTest(bool IsTrue) const
{
    if (Kind == Content::AnyBoolean || (Kind == Content::NotNil && !IsTrue))
        return FromBoolean(IsTrue);
    if (Kind == Content::NotNil)
        return {Content::Truthy};
    if (Kind >= Content::NotBoolean)
        return {IsTrue ? Content::Truthy : Content::Falsy};
    return *this;
}

// Any value except this one

KnownValue KnownValue::Opposite() const
{
    KnownValue Result = *this;
    switch (Kind)
    {
    case Content::Nil:
        return {Content::NotNil};
    case Content::Boolean:
        Result.Kind = Content::NotBoolean;
        return Result;
    case Content::Number:
        Result.Kind = Content::NotNumber;
        return Result;
    case Content::String:
        Result.Kind = Content::NotString;
        return Result;
    default:
        return {Content::Unknown};
    }
}

std::optional<bool> AreEqual(const KnownValue &Left, const KnownValue &Right)
{
    if (Left.IsKnown() && Right.IsKnown())
        return Left.IsEqualTo(Right);
    if ((Left.IsKnown() && Left.Opposite() == Right) || (Right.IsKnown() && Right.Opposite() == Left))
        return false;
    if ((Left.Kind == Content::Nil && !CanBeNil(Right.Kind)) || (Right.Kind == Content::Nil && !CanBeNil(Left.Kind)))
        return false;
    if (HasType(Left.Kind) && HasType(Right.Kind) && TypeOf(Left.Kind) != TypeOf(Right.Kind))
        return false;
    const auto LeftTruth = Left.Truth();
    const auto RightTruth = Right.Truth();
    if (LeftTruth && RightTruth && *LeftTruth != *RightTruth)
        return false;
    return std::nullopt;
}

std::optional<bool> IsLess(const KnownValue &Left, const KnownValue &Right, bool OrEqual)
{
    if (Left.Kind == Content::Number && Right.Kind == Content::Number)
        return OrEqual ? Left.Number <= Right.Number : Left.Number < Right.Number;
    if (Left.Kind == Content::String && Right.Kind == Content::String)
        return OrEqual ? Left.Text->compare(*Right.Text) <= 0 : Left.Text->compare(*Right.Text) < 0;
    return std::nullopt;
}

// Putting two values together

namespace
{
bool IsOther(Content Kind)
{
    return Kind >= Content::NotBoolean && Kind <= Content::NotString;
}

bool IsNever(const KnownValue &Value, const KnownValue &Other)
{
    KnownValue Excluded = Other;
    Excluded.Kind = Other.Kind == Content::NotBoolean  ? Content::Boolean
                    : Other.Kind == Content::NotNumber ? Content::Number
                                                       : Content::String;
    return AreEqual(Value, Excluded) == false;
}
}

KnownValue Join(const KnownValue &Left, const KnownValue &Right)
{
    if (Left == Right)
        return Left;
    if (Left.IsOwnTable() && Right.IsOwnTable())
        return {Content::OwnTable};
    if (HasType(Left.Kind) && TypeOf(Left.Kind) == TypeOf(Right.Kind))
        return {TypeOf(Left.Kind)};
    if (IsOther(Left.Kind) && IsNever(Right, Left))
        return Left;
    if (IsOther(Right.Kind) && IsNever(Left, Right))
        return Right;
    const auto Truth = Left.Truth();
    if (!Truth || Truth != Right.Truth())
        return {CanBeNil(Left.Kind) || CanBeNil(Right.Kind) ? Content::Unknown : Content::NotNil};
    return {*Truth ? Content::Truthy : Content::Falsy};
}

KnownValue Calculate(Opcode Op, const KnownValue &Left, const KnownValue &Right)
{
    if (!Left.IsNumber() || !Right.IsNumber())
        return {Content::Unknown};
    if (Left.Kind != Content::Number || Right.Kind != Content::Number)
        return {Content::AnyNumber};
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
        return B == 0 ? KnownValue{Content::AnyNumber} : KnownValue{Content::Number, A / B};
    case Opcode::FloorDivide:
    case Opcode::FloorDivideConstant:
        return B == 0 ? KnownValue{Content::AnyNumber} : KnownValue{Content::Number, std::floor(A / B)};
    case Opcode::Power:
    case Opcode::PowerConstant:
        return {Content::Number, Power(A, B)};
    default:
        return {Content::Unknown};
    }
}
}
