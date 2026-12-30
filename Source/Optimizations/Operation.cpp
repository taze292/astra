#include "Operation.hpp"

#include "CodeEditor.hpp"

#include <algorithm>
#include <functional>

namespace Astra
{
namespace
{
constexpr std::uint32_t NotEqualBit = 1u << 31;

const Constant *NameConstant(const Instruction &Instr, const Prototype &Proto)
{
    switch (Instr.Op)
    {
    case Opcode::GetGlobal:
    case Opcode::SetGlobal:
    case Opcode::GetTableString:
    case Opcode::SetTableString:
    case Opcode::GetUserdataString:
    case Opcode::SetUserdataString:
    case Opcode::NameCall:
    case Opcode::NameCallUserdata:
        return &Proto.Constants[Instr.Aux &
                                (Instr.Op == Opcode::GetUserdataString || Instr.Op == Opcode::SetUserdataString ||
                                         Instr.Op == Opcode::NameCallUserdata
                                     ? 0xffffu
                                     : 0xffffffffu)];
    default:
        return nullptr;
    }
}

std::string ImportName(const Instruction &Instr, const Prototype &Proto)
{
    std::string Name;
    for (unsigned Position = 0; Position < Instr.Aux >> 30; ++Position)
        Name += Proto.Constants[(Instr.Aux >> (20 - 10 * Position)) & 1023].Text + '.';
    return Name;
}

class OperationReader
{
public:
    OperationReader(const Prototype &Proto, const Instruction &Instr, const Registers &State, MatchValues &Values,
                    Operation &Result)
        : Proto(Proto), Instr(Instr), State(State), Values(Values), Result(Result)
    {
    }

    bool Read()
    {
        Result.Kind = GeneralKind(Instr.Op);
        const unsigned A = Instr.A, B = Instr.B, C = Instr.C;
        switch (Instr.Op)
        {
        case Opcode::GetTableNumber:
            return Use(State.Values[B], NumberValue(C + 1)) && Give(A);
        case Opcode::SetTableNumber:
            return Use(State.Values[A], State.Values[B], NumberValue(C + 1));
        case Opcode::GetTable:
        case Opcode::Add:
        case Opcode::Subtract:
        case Opcode::Multiply:
        case Opcode::Divide:
        case Opcode::Modulo:
        case Opcode::Power:
        case Opcode::FloorDivide:
            return Use(State.Values[B], State.Values[C]) && Give(A);
        case Opcode::SetTable:
            return Use(State.Values[A], State.Values[B], State.Values[C]);
        case Opcode::GetTableString:
        case Opcode::GetUserdataString:
            return Use(State.Values[B], ConstantValue(*NameConstant(Instr, Proto))) && Give(A);
        case Opcode::SetTableString:
        case Opcode::SetUserdataString:
            return Use(State.Values[A], State.Values[B], ConstantValue(*NameConstant(Instr, Proto)));
        case Opcode::NameCall:
        case Opcode::NameCallUserdata:
            return Use(State.Values[B], ConstantValue(*NameConstant(Instr, Proto))) && Give(A);
        case Opcode::AddConstant:
        case Opcode::SubtractConstant:
        case Opcode::MultiplyConstant:
        case Opcode::DivideConstant:
        case Opcode::ModuloConstant:
        case Opcode::PowerConstant:
        case Opcode::FloorDivideConstant:
            return Use(State.Values[B], ConstantValue(Proto.Constants[C])) && Give(A);
        case Opcode::ConstantSubtract:
        case Opcode::ConstantDivide:
            return Use(ConstantValue(Proto.Constants[B]), State.Values[C]) && Give(A);
        case Opcode::Negate:
        case Opcode::Length:
            return Use(State.Values[B]) && Give(A);
        case Opcode::GetGlobal:
        case Opcode::SetGlobal:
            Result.Detail = NameConstant(Instr, Proto)->Text;
            return Instr.Op == Opcode::GetGlobal ? Give(A) : Use(State.Values[A]);
        case Opcode::GetImport:
            Result.Detail = ImportName(Instr, Proto);
            return Give(A);
        case Opcode::Concat:
            UseRange(B, C + 1);
            return Give(A);
        case Opcode::NewTable:
            Result.Count = B;
            Result.Detail = std::to_string(Instr.Aux);
            return Give(A);
        case Opcode::DuplicateTable:
            for (const auto &[Key, Value] : Proto.Constants[unsigned(Instr.D)].Entries)
                Result.Fields.push_back({ConstantValue(Proto.Constants[Key]),
                                         Value < 0 ? MatchValues::Unknown : ConstantValue(Proto.Constants[Value])});
            return Give(A);
        case Opcode::SetList:
            Use(State.Values[A]);
            Result.Detail = std::to_string(Instr.Aux);
            return UseList(B, C);
        case Opcode::Call:
        case Opcode::CallFeedback:
            Result.Count = C;
            if (!UseList(A, B ? B + 1 : 0))
                return false;
            for (unsigned Register = A; C && Register < A + C - 1; ++Register)
                Give(Register);
            return true;
        case Opcode::NewClosure:
        case Opcode::DuplicateClosure:
            return ReadClosure();
        default:
            return ReadBranch();
        }
    }

private:
    const Prototype &Proto;
    const Instruction &Instr;
    const Registers &State;
    MatchValues &Values;
    Operation &Result;

    int NumberValue(double Number)
    {
        return Values.FromConstant(MakeNumber(Number));
    }

    int ConstantValue(const Constant &Value)
    {
        return Values.FromConstant(Value);
    }

    template <typename... Inputs> bool Use(Inputs... Added)
    {
        (Result.Inputs.push_back(Added), ...);
        return true;
    }

    bool Give(unsigned Register)
    {
        Result.Outputs.push_back(Register);
        return true;
    }

    void UseRange(unsigned First, unsigned End)
    {
        for (unsigned Register = First; Register < End; ++Register)
            Result.Inputs.push_back(State.Values[Register]);
    }

    bool UseList(unsigned First, unsigned CountAndOne)
    {
        if (CountAndOne)
        {
            UseRange(First, First + CountAndOne - 1);
            return true;
        }
        if (State.Open.Values.empty() || State.Open.Register < First)
            return false;
        UseRange(First, State.Open.Register);
        Result.Inputs.insert(Result.Inputs.end(), State.Open.Values.begin(), State.Open.Values.end());
        Result.Detail += "open";
        return true;
    }

    bool ReadClosure()
    {
        Result.Detail = std::to_string(CreatedPrototype(Instr, Proto));
        for (const auto &Taken : Instr.Captures)
        {
            if (Taken.Kind == CaptureKind::Reference || (Taken.Kind == CaptureKind::Value && Taken.Index == Instr.A))
                return false;
            Use(Taken.Kind == CaptureKind::Value ? State.Values[Taken.Index] : State.Upvalues[Taken.Index]);
        }
        return Give(Instr.A);
    }

    bool ReadBranch()
    {
        const unsigned A = Instr.A;
        Result.IsBranch = true;
        Result.Target = TargetNode(Proto, Instr);
        switch (Instr.Op)
        {
        case Opcode::JumpIfNot:
            Result.IsInverted = true;
            [[fallthrough]];
        case Opcode::JumpIf:
            return Use(State.Values[A]);
        case Opcode::JumpIfNotEqual:
        case Opcode::JumpIfNotLess:
        case Opcode::JumpIfNotLessEqual:
            Result.IsInverted = true;
            [[fallthrough]];
        case Opcode::JumpIfEqual:
        case Opcode::JumpIfLess:
        case Opcode::JumpIfLessEqual:
            return Use(State.Values[A], State.Values[Instr.Aux]);
        case Opcode::JumpCompareNil:
        case Opcode::JumpCompareBoolean:
        {
            Constant Compared;
            if (Instr.Op == Opcode::JumpCompareBoolean)
            {
                Compared.Kind = ConstantKind::Boolean;
                Compared.Index = Instr.Aux & 1;
            }
            Result.IsInverted = (Instr.Aux & NotEqualBit) != 0;
            return Use(State.Values[A], ConstantValue(Compared));
        }
        case Opcode::JumpCompareNumber:
        case Opcode::JumpCompareString:
            Result.IsInverted = (Instr.Aux & NotEqualBit) != 0;
            return Use(State.Values[A], ConstantValue(Proto.Constants[Instr.Aux & 0xffffff]));
        case Opcode::NumericForPrepare:
        case Opcode::NumericForLoop:
            UseRange(A, A + 3);
            for (unsigned Register = Instr.Op == Opcode::NumericForLoop ? A + 2 : A; Register < A + 3; ++Register)
                Give(Register);
            return true;
        case Opcode::GenericForPrepare:
        case Opcode::GenericForPrepareNext:
        case Opcode::GenericForPrepareInext:
            UseRange(A, A + 3);
            return Give(A) && Give(A + 1) && Give(A + 2);
        case Opcode::GenericForLoop:
            UseRange(A, A + 3);
            Result.Count = Instr.Aux & 255;
            for (unsigned Register = A + 2; Register < A + 3 + Result.Count; ++Register)
                Give(Register);
            return true;
        default:
            return false;
        }
    }
};
}

// Kinds of operations

Opcode GeneralKind(Opcode Op)
{
    switch (Op)
    {
    case Opcode::GetTableNumber:
    case Opcode::GetTableString:
    case Opcode::GetUserdataString:
        return Opcode::GetTable;
    case Opcode::SetTableNumber:
    case Opcode::SetTableString:
    case Opcode::SetUserdataString:
        return Opcode::SetTable;
    case Opcode::NameCallUserdata:
        return Opcode::NameCall;
    case Opcode::AddConstant:
        return Opcode::Add;
    case Opcode::SubtractConstant:
    case Opcode::ConstantSubtract:
        return Opcode::Subtract;
    case Opcode::MultiplyConstant:
        return Opcode::Multiply;
    case Opcode::DivideConstant:
    case Opcode::ConstantDivide:
        return Opcode::Divide;
    case Opcode::ModuloConstant:
        return Opcode::Modulo;
    case Opcode::PowerConstant:
        return Opcode::Power;
    case Opcode::FloorDivideConstant:
        return Opcode::FloorDivide;
    case Opcode::CallFeedback:
        return Opcode::Call;
    case Opcode::DuplicateClosure:
        return Opcode::NewClosure;
    case Opcode::JumpIfNot:
        return Opcode::JumpIf;
    case Opcode::JumpIfNotEqual:
    case Opcode::JumpCompareNil:
    case Opcode::JumpCompareBoolean:
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return Opcode::JumpIfEqual;
    case Opcode::JumpIfNotLess:
        return Opcode::JumpIfLess;
    case Opcode::JumpIfNotLessEqual:
        return Opcode::JumpIfLessEqual;
    default:
        return Op;
    }
}

bool IsQuiet(Opcode Op)
{
    switch (Op)
    {
    case Opcode::Nop:
    case Opcode::Coverage:
    case Opcode::NativeCall:
    case Opcode::Move:
    case Opcode::LoadNil:
    case Opcode::LoadBoolean:
    case Opcode::LoadNumber:
    case Opcode::LoadConstant:
    case Opcode::LoadConstantExtended:
    case Opcode::GetUpvalue:
    case Opcode::SetUpvalue:
    case Opcode::Not:
    case Opcode::And:
    case Opcode::Or:
    case Opcode::AndConstant:
    case Opcode::OrConstant:
    case Opcode::Jump:
    case Opcode::JumpBack:
    case Opcode::JumpExtended:
        return true;
    default:
        return IsFastCall(Op) && Op != Opcode::FinishConstruct;
    }
}

bool IsSilentFunction(const Prototype &Proto)
{
    return std::ranges::all_of(Proto.Instructions, [](const Instruction &Instr)
                               { return IsQuiet(Instr.Op) || Instr.Op == Opcode::Return; });
}

std::size_t OperationKey(const Instruction &Instr, const Prototype &Proto)
{
    constexpr std::size_t KindWeight = 1000003;
    std::size_t Key = std::size_t(GeneralKind(Instr.Op)) * KindWeight;
    if (Instr.Op == Opcode::GetImport)
        return Key + std::hash<std::string>()(ImportName(Instr, Proto));
    if (const auto *Name = NameConstant(Instr, Proto); Name && Instr.Op != Opcode::SetGlobal)
        return Key + std::hash<std::string>()(Name->Text);
    return Key;
}

unsigned CreatedPrototype(const Instruction &Instr, const Prototype &Proto)
{
    return Instr.Op == Opcode::NewClosure ? Proto.Children[unsigned(Instr.D)]
                                          : Proto.Constants[unsigned(Instr.D)].Index;
}

bool ReadOperation(const Prototype &Proto, unsigned Node, const Registers &State, MatchValues &Values,
                   Operation &Result)
{
    return OperationReader(Proto, Proto.Instructions[Node], State, Values, Result).Read();
}
}
