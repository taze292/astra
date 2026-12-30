#include "MatchValues.hpp"

#include "CodeEditor.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Astra
{
// Values

int MatchValues::New()
{
    return Next++;
}

int MatchValues::FromConstant(const Constant &Value)
{
    auto [Found, IsNew] = KnownConstants.try_emplace(ConstantKey(Value), Next);
    if (IsNew)
        Constants.emplace(Next++, Value);
    return Found->second;
}

int MatchValues::FromTerm(Opcode Op, int Left, int Right)
{
    if (Left == Unknown || (Right == Unknown && Op != Opcode::Not))
        return New();
    auto [Found, IsNew] = KnownTerms.try_emplace({Op, Left, Right}, Next);
    if (IsNew)
        Terms.emplace(Next++, Term{Op, Left, Right});
    return Found->second;
}

const Constant *MatchValues::ConstantOf(int Value) const
{
    auto Found = Constants.find(Value);
    return Found == Constants.end() ? nullptr : &Found->second;
}

const MatchValues::Term *MatchValues::TermOf(int Value) const
{
    auto Found = Terms.find(Value);
    return Found == Terms.end() ? nullptr : &Found->second;
}

// Constants

std::string ConstantKey(const Constant &Value)
{
    std::string Key(1, char('A' + int(Value.Kind)));
    auto AddBytes = [&](const auto &Part)
    {
        Key.append(reinterpret_cast<const char *>(&Part), sizeof(Part));
    };
    switch (Value.Kind)
    {
    case ConstantKind::Nil:
        break;
    case ConstantKind::Boolean:
        Key += Value.Index ? '1' : '0';
        break;
    case ConstantKind::Number:
        AddBytes(Value.Number);
        break;
    case ConstantKind::String:
        Key += Value.Text;
        break;
    case ConstantKind::Vector:
    case ConstantKind::DoubleVector:
        AddBytes(Value.Vector);
        break;
    default:
        AddBytes(Value.Integer);
        AddBytes(Value.IsNegative);
        AddBytes(Value.Index);
        break;
    }
    return Key;
}

bool IsTruthy(const Constant &Value)
{
    return Value.Kind != ConstantKind::Nil && (Value.Kind != ConstantKind::Boolean || Value.Index != 0);
}

std::optional<Constant> Calculate(Opcode Op, const std::vector<const Constant *> &Inputs)
{
    auto HasKind = [&](ConstantKind Kind)
    {
        return std::ranges::all_of(Inputs, [&](const Constant *Input) { return Input->Kind == Kind; });
    };
    if (Op == Opcode::Concat && HasKind(ConstantKind::String))
    {
        std::string Text;
        for (const auto *Input : Inputs)
            Text += Input->Text;
        return MakeText(std::move(Text));
    }
    if (Op == Opcode::Length && HasKind(ConstantKind::String))
        return MakeNumber(double(Inputs[0]->Text.size()));
    if (!HasKind(ConstantKind::Number))
        return std::nullopt;

    const double Left = Inputs[0]->Number;
    const double Right = Inputs.back()->Number;
    switch (Op)
    {
    case Opcode::Negate:
        return MakeNumber(-Left);
    case Opcode::Add:
        return MakeNumber(Left + Right);
    case Opcode::Subtract:
        return MakeNumber(Left - Right);
    case Opcode::Multiply:
        return MakeNumber(Left * Right);
    case Opcode::Divide:
        return MakeNumber(Left / Right);
    case Opcode::Modulo:
        return MakeNumber(Left - std::floor(Left / Right) * Right);
    case Opcode::Power:
        return MakeNumber(std::pow(Left, Right));
    case Opcode::FloorDivide:
        return MakeNumber(std::floor(Left / Right));
    default:
        return std::nullopt;
    }
}

std::optional<bool> CompareConstants(Opcode Op, const Constant &Left, const Constant &Right)
{
    const bool AreNumbers = Left.Kind == ConstantKind::Number && Right.Kind == ConstantKind::Number;
    if (Op == Opcode::JumpIfEqual)
    {
        if (AreNumbers)
            return Left.Number == Right.Number;
        const bool IsSimple = Left.Kind <= ConstantKind::String && Right.Kind <= ConstantKind::String;
        return IsSimple ? std::optional(ConstantKey(Left) == ConstantKey(Right)) : std::nullopt;
    }
    if (!AreNumbers)
        return std::nullopt;
    return Op == Opcode::JumpIfLess ? Left.Number < Right.Number : Left.Number <= Right.Number;
}
}
