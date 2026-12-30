#include "KnownBranches.hpp"

#include "RegisterUse.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string_view>

namespace Astra
{
namespace
{
constexpr std::size_t MaxCells = 4000000;

// Values that are always the same

struct KnownValue
{
    enum class Content
    {
        NotReached,
        Nil,
        Boolean,
        Number,
        String,
        Unknown
    };

    Content Kind = Content::NotReached;
    double Number = 0;
    std::string_view Text = {};

    bool operator==(const KnownValue &Other) const
    {
        return Kind == Other.Kind && Text == Other.Text &&
               (Number == Other.Number || (std::isnan(Number) && std::isnan(Other.Number)));
    }

    bool IsKnown() const
    {
        return Kind != Content::NotReached && Kind != Content::Unknown;
    }

    bool IsTrue() const
    {
        return Kind != Content::Nil && (Kind != Content::Boolean || Number != 0);
    }

    bool IsEqualTo(const KnownValue &Other) const
    {
        return Kind == Other.Kind && Text == Other.Text && Number == Other.Number;
    }
};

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
    default:
        return {Content::Unknown};
    }
}

// Finding them in the whole function

class BranchFinder
{
public:
    BranchFinder(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
        : Proto(Proto), Blocks(Blocks), Budget(Budget), Registers(Proto.StackSize), IsCaptured(Registers),
          Before(Blocks.size() * Registers), IsReached(Blocks.size())
    {
        for (const auto &Instr : Proto.Instructions)
            for (const auto &Taken : Instr.Captures)
                if (Taken.Kind == CaptureKind::Reference)
                    IsCaptured[Taken.Index] = true;
    }

    void Run()
    {
        std::vector<KnownValue> Start(Registers);
        for (unsigned Register = 0; Register < Registers; ++Register)
            Start[Register] = {Content::Unknown};
        Reach(0, Start);
        while (!Pending.empty())
        {
            const unsigned Block = *Pending.begin();
            Pending.erase(Pending.begin());
            Visit(Block);
        }
        std::vector<unsigned> Shortened;
        for (unsigned Block = 0; Block < Blocks.size(); ++Block)
            if (IsReached[Block] && RemoveBranch(Block))
                Shortened.push_back(Block);
        for (unsigned Block : Shortened)
            RemoveUnusedValues(Blocks[Block]);
    }

private:
    const Prototype &Proto;
    std::vector<CodeBlock> &Blocks;
    AnalysisBudget &Budget;
    const unsigned Registers;
    std::vector<bool> IsCaptured;
    std::vector<KnownValue> Before;
    std::vector<bool> IsReached;
    std::set<unsigned> Pending;

    void Reach(unsigned Block, const std::vector<KnownValue> &Values)
    {
        if (Block == CodeBlock::None)
            return;
        Budget.Spend(1 + Registers);
        bool HasChanged = !IsReached[Block];
        IsReached[Block] = true;
        for (unsigned Register = 0; Register < Registers; ++Register)
        {
            auto &Known = Before[std::size_t(Block) * Registers + Register];
            if (Known == Values[Register] || Known.Kind == Content::Unknown)
                continue;
            Known = Known.Kind == Content::NotReached ? Values[Register] : KnownValue{Content::Unknown};
            HasChanged = true;
        }
        if (HasChanged)
            Pending.insert(Block);
    }

    std::vector<KnownValue> ValuesAfter(unsigned Block) const
    {
        const auto First = Before.begin() + std::ptrdiff_t(std::size_t(Block) * Registers);
        std::vector<KnownValue> Values(First, First + Registers);
        for (unsigned Node = Blocks[Block].First; Node < Blocks[Block].End; ++Node)
            Execute(Proto.Instructions[Node], Values);
        return Values;
    }

    void Visit(unsigned Block)
    {
        const auto Values = ValuesAfter(Block);
        const auto Taken = FindResult(Block, Values);
        const auto &Current = Blocks[Block];
        if (!Taken || *Taken)
            Reach(Current.Target, Values);
        if (!Taken || !*Taken)
            Reach(Current.Next, Values);
        const bool IsGenericLoop = !Current.IsEmpty() && IsGenericForPrepare(Proto.Instructions[Current.End - 1].Op);
        if (IsGenericLoop)
            Reach(Current.Target, Values);
    }

    bool RemoveBranch(unsigned Block)
    {
        const auto Taken = FindResult(Block, ValuesAfter(Block));
        if (!Taken)
            return false;
        auto &Current = Blocks[Block];
        Current.Next = *Taken ? Current.Target : Current.Next;
        Current.Target = CodeBlock::None;
        --Current.End;
        return true;
    }

    // Values that only the removed branches used

    static bool IsCalculation(const Instruction &Instr)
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

    void RemoveUnusedValues(CodeBlock &Block)
    {
        while (!Block.IsEmpty())
        {
            const auto &Last = Proto.Instructions[Block.End - 1];
            if (!IsCalculation(Last) || IsCaptured[Last.A] || IsReadAfter(Block, Last.A))
                return;
            --Block.End;
        }
    }

    bool IsReadAfter(const CodeBlock &Start, unsigned Register)
    {
        std::vector<bool> IsSeen(Blocks.size());
        std::vector<unsigned> Waiting{Start.Next};
        while (!Waiting.empty())
        {
            const unsigned Index = Waiting.back();
            Waiting.pop_back();
            if (Index == CodeBlock::None || IsSeen[Index])
                continue;
            IsSeen[Index] = true;
            bool IsReplaced = false;
            for (unsigned Node = Blocks[Index].First; Node < Blocks[Index].End && !IsReplaced; ++Node)
            {
                Budget.Spend();
                const auto &Instr = Proto.Instructions[Node];
                const auto Read = ReadRegisters(Instr, Proto);
                const bool IsRead = std::ranges::find(Read, Register) != Read.end();
                if (IsRead && Instr.Op != Opcode::CloseUpvalues)
                    return true;
                const auto Written = WrittenRegisters(Instr, Proto);
                IsReplaced = std::ranges::find(Written, Register) != Written.end();
            }
            if (IsReplaced)
                continue;
            Waiting.push_back(Blocks[Index].Next);
            Waiting.push_back(Blocks[Index].Target);
        }
        return false;
    }

    void Execute(const Instruction &Instr, std::vector<KnownValue> &Values) const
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
        default:
            break;
        }
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            if (Register < Registers)
                Values[Register] = IsCaptured[Register] ? KnownValue{Content::Unknown} : Result;
    }

    std::optional<bool> FindResult(unsigned Block, const std::vector<KnownValue> &Values) const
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
};
}

void RemoveKnownBranches(const Prototype &Proto, std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget)
{
    if (Blocks.size() * std::max(1u, Proto.StackSize) <= MaxCells)
        BranchFinder(Proto, Blocks, Budget).Run();
}
}
