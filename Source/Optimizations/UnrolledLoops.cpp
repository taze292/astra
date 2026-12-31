#include "UnrolledLoops.hpp"

#include "CodeEditor.hpp"
#include "CounterFormula.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <bit>
#include <functional>
#include <iterator>
#include <map>
#include <optional>

namespace Astra
{
namespace
{
constexpr unsigned None = NewInstruction::None;
constexpr unsigned MaxRoundLength = 200;
constexpr unsigned MaxRounds = 25;
constexpr unsigned MinRounds = 3;
constexpr unsigned MinLengthWithoutLines = 3;
constexpr unsigned LoopRegisters = 3;
constexpr unsigned FormulaRegisters = 4;

struct UnrolledLoop
{
    unsigned First = 0;
    unsigned Length = 0;
    unsigned Rounds = 0;
    std::vector<double> Counter;
    std::map<unsigned, CounterFormula> Formulas;

    unsigned End() const
    {
        return First + Length * Rounds;
    }
};

// Constants that can depend on the counter

bool LoadsNumber(const Instruction &Instr, const Prototype &Proto)
{
    return Instr.Op == Opcode::LoadNumber ||
           (Instr.Op == Opcode::LoadConstant && Proto.Constants[unsigned(Instr.D)].Kind == ConstantKind::Number);
}

CounterValue NumberValue(double Number)
{
    return {ConstantKind::Number, Number, {}, nullptr};
}

CounterValue ValueOf(const Constant &Source)
{
    return {Source.Kind, Source.Number, Source.Text, &Source};
}

std::optional<CounterValue> FindCounterValue(const Instruction &Instr, const Prototype &Proto)
{
    switch (Instr.Op)
    {
    case Opcode::LoadNumber:
        return NumberValue(Instr.D);
    case Opcode::LoadConstant:
        return ValueOf(Proto.Constants[unsigned(Instr.D)]);
    case Opcode::GetTableNumber:
    case Opcode::SetTableNumber:
        return NumberValue(Instr.C + 1);
    case Opcode::GetTableString:
    case Opcode::SetTableString:
        return ValueOf(Proto.Constants[Instr.Aux]);
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::DivideConstant:
    case Opcode::ModuloConstant:
    case Opcode::PowerConstant:
    case Opcode::FloorDivideConstant:
        return ValueOf(Proto.Constants[Instr.C]);
    case Opcode::ConstantSubtract:
    case Opcode::ConstantDivide:
        return ValueOf(Proto.Constants[Instr.B]);
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return ValueOf(Proto.Constants[Instr.Aux & 0xffffff]);
    default:
        return std::nullopt;
    }
}

bool IsSameValue(const CounterValue &Left, const CounterValue &Right)
{
    if (Left.Kind != Right.Kind || Left.Number != Right.Number || Left.Text != Right.Text)
        return false;
    if (!Left.Source || !Right.Source || Left.Source == Right.Source)
        return true;
    return Left.Source->Vector == Right.Source->Vector && Left.Source->Integer == Right.Source->Integer &&
           Left.Source->IsNegative == Right.Source->IsNegative && Left.Source->Index == Right.Source->Index &&
           Left.Source->Entries == Right.Source->Entries;
}

bool HasSameOperands(const Instruction &Left, const Instruction &Right, const Prototype &Proto)
{
    if (LoadsNumber(Left, Proto) && LoadsNumber(Right, Proto))
        return Left.A == Right.A;
    if (Left.Op != Right.Op || Left.A != Right.A || Left.Captures.size() != Right.Captures.size())
        return false;
    for (std::size_t Index = 0; Index < Left.Captures.size(); ++Index)
        if (Left.Captures[Index].Kind != Right.Captures[Index].Kind ||
            Left.Captures[Index].Index != Right.Captures[Index].Index)
            return false;

    switch (Left.Op)
    {
    case Opcode::LoadConstant:
        return true;
    case Opcode::GetTableNumber:
    case Opcode::SetTableNumber:
    case Opcode::GetTableString:
    case Opcode::SetTableString:
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::DivideConstant:
    case Opcode::ModuloConstant:
    case Opcode::PowerConstant:
    case Opcode::FloorDivideConstant:
        return Left.B == Right.B;
    case Opcode::ConstantSubtract:
    case Opcode::ConstantDivide:
        return Left.C == Right.C;
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return (Left.Aux >> 31) == (Right.Aux >> 31);
    case Opcode::FastCall:
    case Opcode::FastCall1:
    case Opcode::FastCall2:
    case Opcode::FastCall2Constant:
    case Opcode::FastCall3:
        return true;
    case Opcode::CallFeedback:
        return Left.B == Right.B && Left.C == Right.C;
    default:
        break;
    }
    if (Left.JumpTarget() >= 0)
        return Left.Aux == Right.Aux && (Left.Op != Opcode::LoadBoolean || Left.B == Right.B);
    return Left.B == Right.B && Left.C == Right.C && Left.Aux == Right.Aux;
}

bool HasEffect(const Instruction &Instr)
{
    switch (Instr.Op)
    {
    case Opcode::Call:
    case Opcode::CallFeedback:
    case Opcode::SetTable:
    case Opcode::SetTableString:
    case Opcode::SetTableNumber:
    case Opcode::SetUserdataString:
    case Opcode::SetUpvalue:
    case Opcode::SetGlobal:
        return true;
    default:
        return false;
    }
}

// Finding unrolled loops

struct UsedRegisters
{
    RegisterSet Read;
    RegisterSet Written;
    bool IsKnown = false;
};

class LoopFinder
{
public:
    LoopFinder(const Chunk &Parsed, unsigned Prototype, const FunctionLines &Functions, AnalysisBudget &Budget)
        : Prototype(Prototype), Proto(Parsed.Prototypes[Prototype]), Functions(Functions), Budget(Budget),
          Code(Proto.Instructions), Count(unsigned(Proto.Instructions.size()))
    {
        FindSimilarNodes();
    }

    std::vector<UnrolledLoop> Find()
    {
        std::vector<UnrolledLoop> Loops;
        for (unsigned First = 0; First < Count;)
        {
            auto Found = FindAt(First);
            First = Found.empty() ? std::max(First + 1, LongRunEnd) : Found.back().End();
            std::ranges::move(Found, std::back_inserter(Loops));
        }
        return Loops;
    }

private:
    const unsigned Prototype;
    const Astra::Prototype &Proto;
    const FunctionLines &Functions;
    AnalysisBudget &Budget;
    const std::vector<Instruction> &Code;
    const unsigned Count;
    std::vector<std::uint64_t> Shapes;
    std::vector<unsigned> NextSimilar;
    unsigned LongRunEnd = 0;
    mutable std::vector<UsedRegisters> Registers;
    mutable std::vector<unsigned> RepeatEnds;
    mutable std::vector<unsigned> Targets;
    mutable std::map<unsigned, std::vector<unsigned>> Sources;

    void FindSimilarNodes()
    {
        constexpr std::uint64_t Spread = 0x9e3779b97f4a7c15;
        const unsigned GroupBits = unsigned(std::bit_width(Count));
        std::vector<unsigned> FirstOfGroup(std::size_t(1) << GroupBits, None);
        Shapes.resize(Count);
        NextSimilar.resize(Count);
        for (unsigned Node = Count; Node-- > 0;)
        {
            const std::uint64_t Line = HasLines() ? LineOf(Node) : 0;
            Shapes[Node] = (Line << 32) | ShapeOf(Code[Node], Proto);
            unsigned &Next = FirstOfGroup[(Shapes[Node] * Spread) >> (64 - GroupBits)];
            NextSimilar[Node] = Next;
            Next = Node;
        }
    }

    void FindTargets() const
    {
        if (!Targets.empty())
            return;
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            Targets.push_back(IsFastCall(Code[Node].Op) ? None : TargetNode(Proto, Code[Node]));
            if (Targets[Node] != None)
                Sources[Targets[Node]].push_back(Node);
        }
    }

    static unsigned ShapeOf(const Instruction &Instr, const Astra::Prototype &Proto)
    {
        constexpr unsigned OpcodeWeight = 256;
        const Opcode Op = LoadsNumber(Instr, Proto) ? Opcode::LoadNumber : Instr.Op;
        return unsigned(Op) * OpcodeWeight + (IsFastCall(Op) ? 0 : Instr.A);
    }

    unsigned LineOf(unsigned Node) const
    {
        return Proto.Lines[Code[Node].Pc];
    }

    bool HasLines() const
    {
        return !Proto.Lines.empty();
    }

    std::vector<UnrolledLoop> FindAt(unsigned First)
    {
        if (Code[First].Op == Opcode::PrepareVarargs || Code[First].Op == Opcode::Nop)
            return {};
        const unsigned LastStart = std::min(Count, First + MaxRoundLength + 1);
        unsigned Checked = First;
        for (unsigned Second = NextSimilar[First]; Second < LastStart; Second = NextSimilar[Second])
        {
            Budget.Spend(Second - Checked);
            Checked = Second;
            if (!IsRepeated(First, Second))
                continue;
            UnrolledLoop Loop{First, Second - First, 1, {}, {}};
            Loop.Rounds = CountRounds(Loop);
            if (Loop.Rounds > MaxRounds * MaxRounds)
            {
                LongRunEnd = Loop.End();
                return {};
            }
            if (Loop.Rounds < 2 || HasEarlierRound(Loop) || IsShifted(Loop) || CarriesTemporaries(Loop) ||
                !LooksUnrolled(Loop))
                continue;
            if (IsUnrolled(Loop))
                return {std::move(Loop)};
            if (auto Parts = SplitIntoLoops(Loop); !Parts.empty())
                return Parts;
        }
        Budget.Spend(LastStart - 1 - Checked);
        return {};
    }

    bool IsUnrolled(UnrolledLoop &Loop) const
    {
        return Loop.Rounds <= MaxRounds && FindCounter(Loop) && HasNormalJumps(Loop) &&
               (!Loop.Formulas.empty() || (HasClearLines(Loop) && (Acts(Loop) || !HasOneLine(Loop))));
    }

    std::vector<UnrolledLoop> SplitIntoLoops(const UnrolledLoop &Loop) const
    {
        if (!HasClearLines(Loop))
            return {};
        for (unsigned Rounds = Loop.Rounds / 2; Rounds >= 2; --Rounds)
        {
            if (Loop.Rounds % Rounds != 0)
                continue;
            std::vector<UnrolledLoop> Parts;
            for (unsigned Start = Loop.First; Start < Loop.End(); Start += Loop.Length * Rounds)
            {
                UnrolledLoop Part{Start, Loop.Length, Rounds, {}, {}};
                if (!FindCounter(Part) || Part.Formulas.empty() || !HasNormalJumps(Part))
                    break;
                Parts.push_back(std::move(Part));
            }
            if (Parts.size() == Loop.Rounds / Rounds)
                return Parts;
        }
        return {};
    }

    bool IsRepeated(unsigned Left, unsigned Right) const
    {
        return Shapes[Left] == Shapes[Right] && HasSameOperands(Code[Left], Code[Right], Proto);
    }

    unsigned CountRounds(const UnrolledLoop &Loop) const
    {
        RepeatEnds.resize(MaxRoundLength + 1, 0);
        unsigned &End = RepeatEnds[Loop.Length];
        End = std::max(End, Loop.First);
        while (End + Loop.Length < Count && IsRepeated(End, End + Loop.Length))
        {
            Budget.Spend();
            ++End;
        }
        return (End - Loop.First) / Loop.Length + 1;
    }

    bool HasEarlierRound(const UnrolledLoop &Loop) const
    {
        if (Loop.First < Loop.Length)
            return false;
        for (unsigned Node = Loop.First; Node-- > Loop.First - Loop.Length;)
            if (!IsRepeated(Node, Node + Loop.Length))
                return false;
        return true;
    }

    // Lines

    std::vector<unsigned> LinesOf(const UnrolledLoop &Loop) const
    {
        std::vector<unsigned> Lines;
        for (unsigned Node = Loop.First; Node < Loop.First + Loop.Length; ++Node)
            if (LineOf(Node) != 0)
                Lines.push_back(LineOf(Node));
        return Lines;
    }

    bool HasOneLine(const UnrolledLoop &Loop) const
    {
        const auto Lines = LinesOf(Loop);
        return std::ranges::adjacent_find(Lines, std::ranges::not_equal_to()) == Lines.end();
    }

    bool GoesBack(const UnrolledLoop &Loop) const
    {
        const auto Lines = LinesOf(Loop);
        return !Lines.empty() && Lines.back() > Lines.front();
    }

    bool HasClearLines(const UnrolledLoop &Loop) const
    {
        if (!HasLines())
            return false;
        const auto Lines = LinesOf(Loop);
        if (Lines.empty())
            return false;
        const auto [First, Last] = std::ranges::minmax(Lines);
        return !Functions.AreInAnotherFunction(Prototype, {First, Last});
    }

    bool IsShifted(const UnrolledLoop &Loop) const
    {
        if (!HasLines() || HasOneLine(Loop) || GoesBack(Loop))
            return false;
        for (unsigned Shift = 1; Shift < Loop.Length; ++Shift)
        {
            UnrolledLoop Later{Loop.First + Shift, Loop.Length, 1, {}, {}};
            if (Later.First + Later.Length <= Count && GoesBack(Later) && CountRounds(Later) >= Loop.Rounds)
                return true;
        }
        return false;
    }

    // Values that one round leaves for the next

    std::size_t CountCarried(const UnrolledLoop &Loop) const
    {
        RegisterSet Read;
        RegisterSet Written;
        for (unsigned Node = Loop.First; Node < Loop.First + Loop.Length; ++Node)
        {
            const auto &Used = RegistersOf(Node);
            Read |= Used.Read & ~Written;
            Written |= Used.Written;
        }
        return (Read & Written).count();
    }

    const UsedRegisters &RegistersOf(unsigned Node) const
    {
        if (Registers.empty())
            Registers.resize(Count);
        auto &Used = Registers[Node];
        if (!Used.IsKnown)
        {
            for (unsigned Register : ReadRegisters(Code[Node], Proto))
                Used.Read.set(Register);
            for (unsigned Register : WrittenRegisters(Code[Node], Proto))
                Used.Written.set(Register);
            Used.IsKnown = true;
        }
        return Used;
    }

    bool CarriesTemporaries(const UnrolledLoop &Loop) const
    {
        const std::size_t Carried = CountCarried(Loop);
        for (unsigned Shift = 1; Carried > 0 && Shift < Loop.Length; ++Shift)
        {
            Budget.Spend(Loop.Length);
            const UnrolledLoop Later{Loop.First + Shift, Loop.Length, 1, {}, {}};
            if (Later.First + Later.Length > Count)
                break;
            if (CountCarried(Later) < Carried && CountRounds(Later) >= Loop.Rounds)
                return true;
        }
        return false;
    }

    bool LooksUnrolled(const UnrolledLoop &Loop) const
    {
        if (HasClearLines(Loop) && !HasOneLine(Loop))
            return true;
        if (LeavesEarly(Loop) || (!Acts(Loop) && !HasClearLines(Loop)) ||
            (Loop.Rounds < MinRounds && !(Acts(Loop) && HasClearLines(Loop))))
            return false;
        if (!HasClearLines(Loop))
            return Loop.Length >= MinLengthWithoutLines;
        const unsigned Line = LineOf(Loop.First);
        const bool SharesLine =
            (Loop.First > 0 && LineOf(Loop.First - 1) == Line) || (Loop.End() < Count && LineOf(Loop.End()) == Line);
        return !SharesLine;
    }

    bool LeavesEarly(const UnrolledLoop &Loop) const
    {
        FindTargets();
        for (unsigned Node = Loop.First; Node < Loop.End(); ++Node)
        {
            const unsigned Target = Targets[Node];
            const bool StaysInside = Target == None || (Target >= Loop.First && Target <= Loop.End());
            if (!StaysInside && (Loop.End() >= Count || Target != FinalTarget(Loop.End())))
                return true;
        }
        return false;
    }

    bool Acts(const UnrolledLoop &Loop) const
    {
        const auto Start = Code.begin() + Loop.First;
        return std::any_of(Start, Start + Loop.Length, HasEffect);
    }

    // Jumps

    unsigned FinalTarget(unsigned Node) const
    {
        for (unsigned Step = 0; Step < Count && Node < Count && IsJump(Code[Node].Op); ++Step)
            Node = Targets[Node];
        return Node;
    }

    bool HasNormalJumps(const UnrolledLoop &Loop) const
    {
        const unsigned End = Loop.End();
        if (End >= Count)
            return false;
        FindTargets();
        for (unsigned Offset = 0; Offset < Loop.Length; ++Offset)
            for (unsigned Round = 1; Round < Loop.Rounds; ++Round)
                if (!IsSameJump(Loop, Offset, Round))
                    return false;
        for (unsigned Node = Loop.First + 1; Node < End; ++Node)
        {
            auto Found = Sources.find(Node);
            if (Found == Sources.end())
                continue;
            const unsigned Round = (Node - Loop.First) / Loop.Length;
            const unsigned RoundStart = Loop.First + Round * Loop.Length;
            for (unsigned Source : Found->second)
                if (Source < Loop.First || Source >= End ||
                    (Source < RoundStart && (Node != RoundStart || Source < RoundStart - Loop.Length)))
                    return false;
        }
        return true;
    }

    bool IsSameJump(const UnrolledLoop &Loop, unsigned Offset, unsigned Round) const
    {
        const unsigned First = Targets[Loop.First + Offset];
        const unsigned Other = Targets[Loop.First + Offset + Round * Loop.Length];
        if (First == None || Other == None)
            return First == Other;
        if (First >= Loop.First && First <= Loop.First + Loop.Length)
        {
            const unsigned Expected = First + Round * Loop.Length;
            return Other == Expected || (Expected == Loop.End() && Other == FinalTarget(Expected));
        }
        return Other == First;
    }

    // The counter

    bool IsSameInEveryRound(const UnrolledLoop &Loop, unsigned Offset) const
    {
        const auto &First = Code[Loop.First + Offset];
        for (unsigned Node = Loop.First + Offset + Loop.Length; Node < Loop.End(); Node += Loop.Length)
        {
            const auto &Other = Code[Node];
            if (Other.Op != First.Op || Other.B != First.B || Other.C != First.C || Other.D != First.D ||
                Other.Aux != First.Aux)
                return false;
        }
        const auto Value = FindCounterValue(First, Proto);
        return !Value || IsSameValue(*Value, *Value);
    }

    std::vector<CounterValue> ValuesAt(const UnrolledLoop &Loop, unsigned Offset) const
    {
        std::vector<CounterValue> Values;
        Values.reserve(Loop.Rounds);
        for (unsigned Round = 0; Round < Loop.Rounds; ++Round)
            if (auto Value = FindCounterValue(Code[Loop.First + Offset + Round * Loop.Length], Proto))
                Values.push_back(*Value);
        return Values;
    }

    static bool IsConstant(const std::vector<CounterValue> &Values)
    {
        return std::ranges::all_of(Values, [&](const CounterValue &Value) { return IsSameValue(Value, Values[0]); });
    }

    static unsigned Strangeness(const UnrolledLoop &Loop)
    {
        constexpr unsigned StepWeight = 10;
        std::size_t Steps = 0;
        for (const auto &[Offset, Formula] : Loop.Formulas)
            Steps += Formula.Steps.size() + (Formula.IsSquare ? 1 : 0);
        const double Step = Loop.Counter[1] - Loop.Counter[0];
        const bool IsUsual = Loop.Counter[0] == 1 && Step == 1;
        return unsigned(Steps + (Steps && !IsUsual ? 1 : 0)) * StepWeight +
               (Step == 1    ? 0
                : Step == -1 ? 1
                             : 4) +
               (Loop.Counter[0] == 1   ? 0
                : Loop.Counter[0] == 0 ? 1
                                       : 2);
    }

    bool FindCounter(UnrolledLoop &Loop) const
    {
        std::vector<ChangingValue> Changing;
        for (unsigned Offset = 0; Offset < Loop.Length; ++Offset)
        {
            if (IsSameInEveryRound(Loop, Offset))
                continue;
            auto Values = ValuesAt(Loop, Offset);
            if (!Values.empty() && !IsConstant(Values))
                Changing.emplace_back(Offset, Values);
        }

        std::vector<double> Usual;
        for (unsigned Round = 1; Round <= Loop.Rounds; ++Round)
            Usual.push_back(Round);
        std::vector<std::vector<double>> Counters;
        for (const auto &Value : Changing)
            if (auto Counter = Value.PossibleCounter())
                Counters.push_back(std::move(*Counter));
        Counters.push_back(std::move(Usual));
        std::ranges::sort(Counters);
        Counters.erase(std::ranges::unique(Counters).begin(), Counters.end());

        Loop.Counter.clear();
        for (const auto &Counter : Counters)
        {
            Budget.Spend(Changing.size() * Loop.Rounds);
            UnrolledLoop Attempt{Loop.First, Loop.Length, Loop.Rounds, Counter, {}};
            for (const auto &Value : Changing)
            {
                auto Formula = Value.FindFormula(Counter);
                if (!Formula)
                    break;
                Attempt.Formulas.emplace(Value.Offset, std::move(*Formula));
            }
            if (Attempt.Formulas.size() != Changing.size())
                continue;
            if (Loop.Counter.empty() || Strangeness(Attempt) < Strangeness(Loop))
                Loop = std::move(Attempt);
        }
        return !Loop.Counter.empty();
    }
};

// Writing the loop

class LoopWriter
{
public:
    LoopWriter(Prototype &Proto, const UnrolledLoop &Loop, unsigned FreeRegister)
        : Proto(Proto), Loop(Loop), Base(FreeRegister), Counter(FreeRegister + 2), Scratch(FreeRegister + LoopRegisters)
    {
    }

    CodeChange Write()
    {
        AddNew(LoadValue(Proto, Base, MakeNumber(Loop.Counter.back())));
        AddNew(LoadValue(Proto, Base + 1, MakeNumber(Loop.Counter[1] - Loop.Counter[0])));
        AddNew(LoadValue(Proto, Counter, MakeNumber(Loop.Counter[0])));
        AddNew(MakeInstruction(Opcode::NumericForPrepare, Base));
        Code.back().OldTarget = Loop.End();

        const auto Body = unsigned(Code.size());
        for (unsigned Offset = 0; Offset < Loop.Length; ++Offset)
            WriteInstruction(Offset);
        const auto Tail = unsigned(Code.size());
        AddNew(MakeInstruction(Opcode::NumericForLoop, Base));
        Code.back().InnerTarget = Body;

        for (unsigned Node = Body; Node < Tail; ++Node)
        {
            auto &Added = Code[Node];
            if (Added.OldTarget == None)
                continue;
            if (Added.OldTarget == Loop.First + Loop.Length)
                Added.InnerTarget = Tail;
            else if (Added.OldTarget >= Loop.First && Added.OldTarget < Loop.First + Loop.Length)
                Added.InnerTarget = Starts[Added.OldTarget - Loop.First];
        }
        return {Loop.First, Loop.End(), std::move(Code)};
    }

private:
    Prototype &Proto;
    const UnrolledLoop &Loop;
    const unsigned Base;
    const unsigned Counter;
    const unsigned Scratch;
    std::vector<NewInstruction> Code;
    std::vector<unsigned> Starts;

    void AddNew(Instruction Instr)
    {
        Code.push_back({std::move(Instr)});
    }

    void WriteInstruction(unsigned Offset)
    {
        Starts.push_back(unsigned(Code.size()));
        const unsigned Node = Loop.First + Offset;
        const Instruction Old = Proto.Instructions[Node];
        const unsigned Target = TargetNode(Proto, Old);
        auto Found = Loop.Formulas.find(Offset);
        if (IsFastCall(Old.Op))
        {
            Code.push_back({MakeInstruction(Opcode::Nop, 0), Node});
            return;
        }
        if (Found == Loop.Formulas.end())
        {
            Code.push_back({Old, Node, Target});
            return;
        }

        const auto &Formula = Found->second;
        if (Old.Op == Opcode::LoadNumber || Old.Op == Opcode::LoadConstant)
        {
            WriteFormula(Proto, Formula, Counter, Old.A, Scratch, Code);
            Code[Starts.back()].OldNode = Node;
            return;
        }
        unsigned Value = Counter;
        if (Formula.IsText || Formula.IsSquare || !Formula.Steps.empty())
        {
            Value = Scratch;
            WriteFormula(Proto, Formula, Counter, Value, Scratch, Code);
        }
        Code.push_back({UseRegister(Old, Value), Node, Target});
    }

    static Instruction UseRegister(const Instruction &Old, unsigned Value)
    {
        switch (Old.Op)
        {
        case Opcode::GetTableNumber:
        case Opcode::GetTableString:
            return MakeInstruction(Opcode::GetTable, Old.A, Old.B, Value);
        case Opcode::SetTableNumber:
        case Opcode::SetTableString:
            return MakeInstruction(Opcode::SetTable, Old.A, Old.B, Value);
        case Opcode::AddConstant:
            return MakeInstruction(Opcode::Add, Old.A, Old.B, Value);
        case Opcode::SubtractConstant:
            return MakeInstruction(Opcode::Subtract, Old.A, Old.B, Value);
        case Opcode::MultiplyConstant:
            return MakeInstruction(Opcode::Multiply, Old.A, Old.B, Value);
        case Opcode::DivideConstant:
            return MakeInstruction(Opcode::Divide, Old.A, Old.B, Value);
        case Opcode::ModuloConstant:
            return MakeInstruction(Opcode::Modulo, Old.A, Old.B, Value);
        case Opcode::PowerConstant:
            return MakeInstruction(Opcode::Power, Old.A, Old.B, Value);
        case Opcode::FloorDivideConstant:
            return MakeInstruction(Opcode::FloorDivide, Old.A, Old.B, Value);
        case Opcode::ConstantSubtract:
            return MakeInstruction(Opcode::Subtract, Old.A, Value, Old.C);
        case Opcode::ConstantDivide:
            return MakeInstruction(Opcode::Divide, Old.A, Value, Old.C);
        default:
            break;
        }
        const bool IsInverted = Old.Aux >> 31;
        auto Instr = MakeInstruction(IsInverted ? Opcode::JumpIfNotEqual : Opcode::JumpIfEqual, Old.A);
        Instr.Aux = Value;
        return Instr;
    }
};
}

bool FunctionLines::AreInAnotherFunction(unsigned Prototype, const LineRange &Lines) const
{
    const auto &Own = Ranges[Prototype];
    for (unsigned Other = 0; Other < Ranges.size(); ++Other)
    {
        const auto &Range = Ranges[Other];
        const bool IsAround = Range.First <= Own.First && Range.Last >= Own.Last;
        if (Range.First <= Lines.First && Range.Last >= Lines.Last && Other != MainPrototype && !IsAround)
            return true;
    }
    return false;
}

bool RestoreUnrolledLoops(Chunk &Parsed, unsigned Prototype, const FunctionLines &Functions, AnalysisBudget &Budget)
{
    auto &Proto = Parsed.Prototypes[Prototype];
    constexpr unsigned MaxRegisters = 250;
    if (Proto.StackSize + LoopRegisters + FormulaRegisters > MaxRegisters)
        return false;
    const auto Loops = LoopFinder(Parsed, Prototype, Functions, Budget).Find();
    if (Loops.empty())
        return false;

    std::vector<CodeChange> Changes;
    for (const auto &Loop : Loops)
        Changes.push_back(LoopWriter(Proto, Loop, Proto.StackSize).Write());
    Proto.StackSize += LoopRegisters + FormulaRegisters;
    Proto.AddedRegisters += LoopRegisters + FormulaRegisters;
    ChangeCode(Proto, Changes);
    return true;
}
}
