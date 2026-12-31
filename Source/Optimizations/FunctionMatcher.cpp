#include "FunctionMatcher.hpp"

#include "CodeEditor.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace Astra
{
namespace
{
constexpr unsigned MaxGuesses = 3;
constexpr unsigned MaxAttempts = 120;
constexpr unsigned MaxSteps = 3000;
constexpr unsigned MaxQuietSteps = 64;
constexpr unsigned GuessWindow = 48;
constexpr unsigned MaxMissingResults = 2;

bool IsArithmetic(Opcode Kind)
{
    return (Kind >= Opcode::Add && Kind <= Opcode::Power) || Kind == Opcode::FloorDivide || Kind == Opcode::Negate ||
           Kind == Opcode::Length || Kind == Opcode::Concat;
}

bool IsLoopBranch(Opcode Kind)
{
    return IsLoopInstruction(Kind);
}

unsigned LineOf(const Prototype &Proto, unsigned Node)
{
    return Proto.Lines[Proto.Instructions[Node].Pc];
}
}

FunctionMatcher::ParameterUse FunctionMatcher::UseIn(Opcode Kind)
{
    if (Kind == Opcode::JumpIf)
        return ParameterUse::Condition;
    const bool NeedsNumber = (Kind >= Opcode::Add && Kind <= Opcode::Power) || Kind == Opcode::FloorDivide ||
                             Kind == Opcode::Negate || Kind == Opcode::JumpIfLess || Kind == Opcode::JumpIfLessEqual;
    if (Kind == Opcode::Concat || Kind == Opcode::Length)
        return ParameterUse::Text;
    return NeedsNumber ? ParameterUse::Number : ParameterUse::Anything;
}

FunctionMatcher::FunctionMatcher(Body Callee, Body Caller, RegisterSet SharedRegisters,
                                 std::vector<UpvalueSource> Upvalues, ConstantNumbers &Constants,
                                 AnalysisBudget &Budget)
    : Callee(Callee), Caller(Caller), SharedRegisters(SharedRegisters), Upvalues(std::move(Upvalues)),
      IsSilent(IsSilentFunction(Callee.Proto)), Budget(Budget), Values(Constants)
{
    Start.Callee.Values.assign(Callee.Proto.StackSize, MatchValues::Unknown);
    for (unsigned Index = 0; Index < Callee.Proto.ParameterCount; ++Index)
        Start.Callee.Values[Index] = MatchValues::Parameter(Index);
    for (unsigned Register = 0; Register < Caller.Proto.StackSize; ++Register)
        Start.Caller.Values.push_back(MatchValues::AtStart(Register));

    auto &CallerUpvalueStarts = Start.Caller.Upvalues;
    auto &UpvalueStarts = Start.Callee.Upvalues;
    for (unsigned Index = 0; Index < Caller.Proto.UpvalueCount; ++Index)
        CallerUpvalueStarts.push_back(Values.New());
    for (const auto &Source : this->Upvalues)
    {
        if (Source.Where == UpvalueSource::Place::Register)
            UpvalueStarts.push_back(MatchValues::AtStart(Source.Index));
        else if (Source.Where == UpvalueSource::Place::Upvalue)
            UpvalueStarts.push_back(CallerUpvalueStarts[Source.Index]);
        else
            UpvalueStarts.push_back(Values.New());
    }
}

std::optional<InlinedCall> FunctionMatcher::MatchAt(unsigned First)
{
    Guesses.clear();
    Attempts = 0;
    Steps = 0;
    return TryWithGuesses(First, 0, 0);
}

// Trying values for parameters

std::optional<InlinedCall> FunctionMatcher::TryWithGuesses(unsigned First, unsigned Depth, unsigned OldSteps)
{
    if (++Attempts > MaxAttempts)
        return std::nullopt;
    const unsigned StepsBefore = Steps;
    if (Run(First))
        return FindEnd(First);
    const unsigned NewSteps = Steps - StepsBefore;
    if (Depth == MaxGuesses || NewSteps <= OldSteps)
        return std::nullopt;

    std::optional<InlinedCall> Best;
    const auto Unknown = UnknownParameters;
    for (const auto &[Parameter, Use] : Unknown)
    {
        auto OldGuess = Guesses.extract(Parameter);
        for (const auto &Value : PossibleValues(First, Parameter, Use))
        {
            Guesses[Parameter] = Value;
            auto Found = TryWithGuesses(First, Depth + 1, NewSteps);
            if (Found && (!Best || Found->End > Best->End))
                Best = std::move(Found);
            if (Best && !IsFollowedByCallee(Best->End))
                break;
        }
        Guesses.erase(Parameter);
        if (OldGuess)
            Guesses.insert(std::move(OldGuess));
        if (Best)
            break;
    }
    return Best;
}

std::vector<FunctionMatcher::Guess> FunctionMatcher::PossibleValues(unsigned First, unsigned Parameter,
                                                                    ParameterUse Use) const
{
    if (Use == ParameterUse::Condition)
        return {{std::nullopt, false}, {std::nullopt, true}};

    std::vector<Guess> Possible;
    std::set<std::string> Known;
    auto Add = [&](const Constant &Value)
    {
        const bool Fits = Use == ParameterUse::Anything ||
                          Value.Kind == (Use == ParameterUse::Number ? ConstantKind::Number : ConstantKind::String);
        if (Fits && Known.insert(ConstantKey(Value)).second)
            Possible.push_back({Value, false});
    };
    auto AddBoolean = [&](bool IsTrue)
    {
        Constant Value;
        Value.Kind = ConstantKind::Boolean;
        Value.Index = IsTrue ? 1 : 0;
        Add(Value);
    };
    if (Parameter + 1 == Callee.Proto.ParameterCount)
        Add({});
    if (Use == ParameterUse::Anything)
        Possible.push_back({std::nullopt, true});
    Add({});
    AddBoolean(false);
    AddBoolean(true);
    for (const auto &Value : LikelyValues)
        Add(Value);
    for (unsigned Number = 0; Number <= 4; ++Number)
        Add(MakeNumber(Number));

    const auto &Code = Caller.Proto.Instructions;
    for (unsigned Node = First; Node < Code.size() && Node < First + GuessWindow; ++Node)
    {
        const auto &Instr = Code[Node];
        if (Instr.Op == Opcode::LoadNumber)
            Add(MakeNumber(Instr.D));
        else if (Instr.Op == Opcode::LoadConstant)
        {
            const auto &Value = Caller.Proto.Constants[unsigned(Instr.D)];
            if (Value.Kind == ConstantKind::Number || Value.Kind == ConstantKind::String)
                Add(Value);
        }
        else if (Instr.Op >= Opcode::AddConstant && Instr.Op <= Opcode::PowerConstant)
            Add(Caller.Proto.Constants[Instr.C]);
    }
    return Possible;
}

void FunctionMatcher::NoteUnknownParameters(int Value, ParameterUse Use)
{
    if (MatchValues::IsParameter(Value))
    {
        const unsigned Index = MatchValues::IndexOf(Value);
        const auto &Bound = Bindings[Index];
        if (Bound.Value != MatchValues::Unknown || (Bound.IsTrue && Use == ParameterUse::Condition))
            return;
        auto [Known, IsNew] = UnknownParameters.try_emplace(Index, Use);
        if (!IsNew && Known->second != Use)
            Known->second = ParameterUse::Anything;
    }
    else if (const auto *Term = Values.TermOf(Value))
    {
        NoteUnknownParameters(Term->Left,
                              Use == ParameterUse::Condition ? ParameterUse::Condition : ParameterUse::Anything);
        NoteUnknownParameters(Term->Right, Use);
    }
}

// Running both functions

bool FunctionMatcher::Run(unsigned First)
{
    Bindings.assign(Callee.Proto.ParameterCount, {});
    for (const auto &[Parameter, Guessed] : Guesses)
    {
        if (Guessed.Value)
            Bindings[Parameter] = {Values.FromConstant(*Guessed.Value), true, false, std::nullopt};
        else
            Bindings[Parameter].IsTrue = Guessed.IsTrue;
    }
    Visited.clear();
    Returns.clear();
    Pending.clear();
    CoveredNodes.clear();
    Joined.clear();
    UnknownParameters.clear();
    LikelyValues.clear();

    Position Current = Start;
    Current.CallerNode = First;
    if (!Advance(Current))
        return false;
    while (!Pending.empty())
    {
        Current = std::move(Pending.back());
        Pending.pop_back();
        if (!Advance(Current))
            return false;
    }
    return !Returns.empty() && (IsSilent || !CoveredNodes.empty());
}

bool FunctionMatcher::Advance(Position &Current)
{
    while (true)
    {
        if (++Steps > MaxSteps)
            return false;
        Budget.Spend(Current.Callee.Values.size() + Current.Caller.Values.size());
        if (!RunQuietly(Callee, Current.Callee, Current.CalleeNode, nullptr))
            return false;
        if (Callee.Proto.Instructions[Current.CalleeNode].Op == Opcode::Return)
            return AddReturn(Current);

        if (!Current.ReadyFields.empty())
        {
            Operation &Next = Wanted;
            bool IsUsed = false;
            if (!ReadOperation(Callee.Proto, Current.CalleeNode, Current.Callee, Values, Next) ||
                !UseReadyField(Current, Next, IsUsed) || !HidesReadyTables(Current, Next))
                return false;
            if (IsUsed)
                continue;
        }

        if (CanMatchNext(Current))
        {
            Path.clear();
            OldCaller = Current.Caller;
            OldBindings = Bindings;
            const unsigned OldNode = Current.CallerNode;
            if (RunQuietly(Caller, Current.Caller, Current.CallerNode, &Path) && ReadBoth(Current))
            {
                CoveredNodes.insert(CoveredNodes.end(), Path.begin(), Path.end());
                CoveredNodes.push_back(Current.CallerNode);
                const NodePair Nodes{Current.CalleeNode, Current.CallerNode};
                const auto Known = Visited.find(Nodes);
                if (!HasSameUpvalues(Current) ||
                    (Known != Visited.end() && !HasSameReadyFields(Known->second, Current)))
                    return false;
                const Arrival Result = Arrive(Current);
                if (Result == Arrival::Known)
                    return true;
                if (Result == Arrival::Changed)
                {
                    Current = Known->second;
                    if (!ReadBoth(Current) || !HasSameUpvalues(Current))
                        return false;
                }
                if (!RunTogether(Current, Wanted, Found))
                    return false;
                if (Wanted.IsBranch)
                    return FollowBoth(Current, Wanted, Found);
                continue;
            }
            std::swap(Current.Caller, OldCaller);
            std::swap(Bindings, OldBindings);
            Current.CallerNode = OldNode;
        }

        Operation &Known = Wanted;
        if (!ReadOperation(Callee.Proto, Current.CalleeNode, Current.Callee, Values, Known))
            return false;
        for (int Input : Known.Inputs)
        {
            if (Known.IsBranch || IsArithmetic(Known.Kind))
                NoteUnknownParameters(Input, UseIn(Known.Kind));
            else if (Values.TermOf(Input))
                NoteUnknownParameters(Input, ParameterUse::Condition);
            if (const auto *Value = Values.ConstantOf(Input); Value && Known.Kind == Opcode::JumpIfEqual)
                LikelyValues.push_back(*Value);
        }
        if (!RunKnown(Current, Known))
            return false;
    }
}

bool FunctionMatcher::CanMatchNext(const Position &Current) const
{
    const auto &Code = Caller.Proto.Instructions;
    unsigned Node = Current.CallerNode;
    for (unsigned Step = 0; Step < MaxQuietSteps && Node < Code.size(); ++Step)
    {
        const auto &Instr = Code[Node];
        if (!IsQuiet(Instr.Op))
            return GeneralKind(Instr.Op) == GeneralKind(Callee.Proto.Instructions[Current.CalleeNode].Op) &&
                   HasSameLine(Current.CalleeNode, Node);
        Node = Instr.JumpTarget() >= 0 && !IsFastCall(Instr.Op) ? TargetNode(Caller.Proto, Instr) : Node + 1;
    }
    return false;
}

bool FunctionMatcher::ReadBoth(const Position &Current)
{
    return ReadOperation(Callee.Proto, Current.CalleeNode, Current.Callee, Values, Wanted) &&
           ReadOperation(Caller.Proto, Current.CallerNode, Current.Caller, Values, Found) &&
           HasSameLine(Current.CalleeNode, Current.CallerNode) && Wanted.Kind == Found.Kind &&
           Wanted.Detail == Found.Detail && HasSameFields(Wanted, Found) && HasSameInputs(Wanted, Found);
}

bool FunctionMatcher::AddReturn(Position &Current)
{
    if (!Current.ReadyFields.empty())
        return false;
    if (Arrive(Current) == Arrival::Known)
        return true;
    const NodePair Nodes{Current.CalleeNode, Current.CallerNode};
    const auto &Instr = Callee.Proto.Instructions[Current.CalleeNode];
    ReturnPoint Point{Visited.at(Nodes), {}, Instr.B == 0};
    const auto &State = Point.At.Callee;
    if (Point.IsOpen && (State.Open.Values.empty() || State.Open.Register < Instr.A))
        return false;
    const unsigned End = Point.IsOpen ? State.Open.Register : Instr.A + Instr.B - 1;
    Point.Values.assign(State.Values.begin() + Instr.A, State.Values.begin() + End);
    if (Point.IsOpen)
        Point.Values.insert(Point.Values.end(), State.Open.Values.begin(), State.Open.Values.end());
    Returns[Nodes] = std::move(Point);
    return true;
}

bool FunctionMatcher::RunQuietly(const Body &Code, Registers &State, unsigned &Node, std::vector<unsigned> *CallerPath)
{
    const auto &Instructions = Code.Proto.Instructions;
    for (unsigned Step = 0; Step < MaxQuietSteps && Node < Instructions.size(); ++Step)
    {
        if (!IsQuiet(Instructions[Node].Op))
            return true;
        if (!RunOnce(Code, State, Node, CallerPath))
            return false;
    }
    return false;
}

bool FunctionMatcher::RunOnce(const Body &Code, Registers &State, unsigned &Node, std::vector<unsigned> *CallerPath)
{
    const auto &Instr = Code.Proto.Instructions[Node];
    if (CallerPath)
        CallerPath->push_back(Node);

    auto Set = [&](int Value)
    {
        State.Values[Instr.A] = Value;
    };
    auto Choose = [&](Opcode Op, int Left, int Right)
    {
        const auto IsTrue = KnownTruth(Left);
        if (!IsTrue)
            return Set(Values.FromTerm(Op, Left, Right));
        Confirm(Left, HasSimpleTruth(Left));
        Set(*IsTrue == (Op == Opcode::And) ? Right : Left);
    };
    switch (Instr.Op)
    {
    case Opcode::Move:
        Set(State.Values[Instr.B]);
        break;
    case Opcode::LoadNil:
        Set(Values.FromConstant({}));
        break;
    case Opcode::LoadBoolean:
    {
        Constant Value;
        Value.Kind = ConstantKind::Boolean;
        Value.Index = Instr.B ? 1 : 0;
        Set(Values.FromConstant(Value));
        break;
    }
    case Opcode::LoadNumber:
        Set(Values.FromConstant(MakeNumber(Instr.D)));
        break;
    case Opcode::LoadConstant:
        Set(Values.FromConstant(Code.Proto, unsigned(Instr.D)));
        break;
    case Opcode::LoadConstantExtended:
        Set(Values.FromConstant(Code.Proto, Instr.Aux));
        break;
    case Opcode::GetUpvalue:
        Set(State.Upvalues[Instr.B]);
        break;
    case Opcode::SetUpvalue:
        if (!CallerPath && Upvalues[Instr.B].Where == UpvalueSource::Place::Nowhere)
            return false;
        State.Upvalues[Instr.B] = State.Values[Instr.A];
        break;
    case Opcode::Not:
        if (const auto IsTrue = KnownTruth(State.Values[Instr.B]))
        {
            Confirm(State.Values[Instr.B], HasSimpleTruth(State.Values[Instr.B]));
            Constant Value;
            Value.Kind = ConstantKind::Boolean;
            Value.Index = *IsTrue ? 0 : 1;
            Set(Values.FromConstant(Value));
        }
        else
            Set(Values.FromTerm(Instr.Op, State.Values[Instr.B], MatchValues::Unknown));
        break;
    case Opcode::And:
    case Opcode::Or:
        Choose(Instr.Op, State.Values[Instr.B], State.Values[Instr.C]);
        break;
    case Opcode::AndConstant:
    case Opcode::OrConstant:
        Choose(Instr.Op == Opcode::AndConstant ? Opcode::And : Opcode::Or, State.Values[Instr.B],
               Values.FromConstant(Code.Proto, Instr.C));
        break;
    default:
        break;
    }
    Node = Instr.JumpTarget() >= 0 && !IsFastCall(Instr.Op) ? TargetNode(Code.Proto, Instr) : Node + 1;
    return true;
}

bool FunctionMatcher::RunTogether(Position &Current, const Operation &Left, const Operation &Right)
{
    const auto &CalleeCode = Callee.Proto.Instructions;
    const auto &LeftInstr = CalleeCode[Current.CalleeNode];
    const auto &RightInstr = Caller.Proto.Instructions[Current.CallerNode];
    if (Left.Kind == Opcode::NewTable && Left.Count != Right.Count)
        return false;
    if (Left.Kind == Opcode::GenericForLoop && Left.Count != Right.Count)
        return false;
    ForgetSharedValues(Current);

    if (Left.Kind == Opcode::Call)
    {
        for (unsigned Register = LeftInstr.A; Register < Callee.Proto.StackSize; ++Register)
            Current.Callee.Values[Register] = MatchValues::Unknown;
        const unsigned CallerEnd = RightInstr.B ? RightInstr.A + RightInstr.B : RightInstr.A + 1;
        for (unsigned Register = RightInstr.A; Register < CallerEnd; ++Register)
            Current.Caller.Values[Register] = MatchValues::Unknown;
        Current.Callee.Open = {};
        Current.Caller.Open = {};
        if (Left.Count != Right.Count)
        {
            const bool IsLast = Left.Count == 0 && Right.Count > 0 && Current.CalleeNode + 1 < CalleeCode.size() &&
                                CalleeCode[Current.CalleeNode + 1].Op == Opcode::Return &&
                                CalleeCode[Current.CalleeNode + 1].B == 0;
            if (!IsLast)
                return false;
            Current.Callee.Open.Register = LeftInstr.A;
            for (unsigned Register : Right.Outputs)
            {
                Current.Callee.Open.Values.push_back(Values.New());
                Current.Caller.Values[Register] = Current.Callee.Open.Values.back();
            }
            if (Right.Outputs.empty())
                Current.Callee.Open.Values.push_back(Values.New());
            ++Current.CalleeNode;
            ++Current.CallerNode;
            return true;
        }
        if (Left.Count == 0)
        {
            const int Value = Values.New();
            Current.Callee.Open = {LeftInstr.A, {Value}};
            Current.Caller.Open = {RightInstr.A, {Value}};
        }
    }

    if (Left.Outputs.size() != Right.Outputs.size())
        return false;
    for (std::size_t Index = 0; Index < Left.Outputs.size(); ++Index)
    {
        const int Value = Values.New();
        Current.Callee.Values[Left.Outputs[Index]] = Value;
        Current.Caller.Values[Right.Outputs[Index]] = Value;
    }
    for (std::size_t Index = 0; Index < Left.Fields.size(); ++Index)
        if (Left.Fields[Index].Value != Right.Fields[Index].Value)
            Current.ReadyFields.push_back({Current.Callee.Values[Left.Outputs[0]], Right.Fields[Index]});
    if (Left.Kind == Opcode::NameCall)
    {
        Current.Callee.Values[LeftInstr.A + 1] = Left.Inputs[0];
        Current.Caller.Values[RightInstr.A + 1] = Right.Inputs[0];
    }
    if (!Left.IsBranch)
    {
        ++Current.CalleeNode;
        ++Current.CallerNode;
    }
    return true;
}

bool FunctionMatcher::FollowBoth(Position &Current, const Operation &Left, const Operation &Right)
{
    const unsigned LeftNext = Current.CalleeNode + 1;
    const unsigned RightNext = Current.CallerNode + 1;
    const bool IsSwapped = Left.IsInverted != Right.IsInverted;
    auto Follow = [&](unsigned LeftNode, unsigned RightNode)
    {
        Position Next = Current;
        Next.CalleeNode = LeftNode;
        Next.CallerNode = RightNode;
        Pending.push_back(std::move(Next));
    };
    if (IsGenericForPrepare(Left.Kind))
    {
        Follow(Left.Target, Right.Target);
        return true;
    }
    if (IsLoopBranch(Left.Kind) && IsSwapped)
        return false;
    Follow(Left.Target, IsSwapped ? RightNext : Right.Target);
    Follow(LeftNext, IsSwapped ? Right.Target : RightNext);
    return true;
}

bool FunctionMatcher::RunKnown(Position &Current, const Operation &Left)
{
    if (IsLoopBranch(Left.Kind))
        return RunKnownLoop(Current, Left);
    if (Left.IsBranch)
    {
        const auto IsTaken = KnownBranch(Left);
        if (!IsTaken)
            return false;
        for (int Input : Left.Inputs)
            Confirm(Input, Left.Kind == Opcode::JumpIf
                               ? HasSimpleTruth(Input)
                               : Left.Kind == Opcode::JumpIfEqual && *IsTaken != Left.IsInverted);
        Current.CalleeNode = *IsTaken ? Left.Target : Current.CalleeNode + 1;
        return true;
    }
    if (!IsArithmetic(Left.Kind))
        return false;
    std::vector<const Constant *> Inputs;
    for (int Input : Left.Inputs)
    {
        Inputs.push_back(KnownConstant(Input));
        if (!Inputs.back())
            return false;
    }
    const auto Result = Calculate(Left.Kind, Inputs);
    if (!Result)
        return false;
    for (int Input : Left.Inputs)
        Confirm(Input, true);
    Current.Callee.Values[Left.Outputs[0]] = Values.FromConstant(*Result);
    ++Current.CalleeNode;
    return true;
}

bool FunctionMatcher::RunKnownLoop(Position &Current, const Operation &Left)
{
    if (Left.Kind != Opcode::NumericForPrepare && Left.Kind != Opcode::NumericForLoop)
        return false;
    std::vector<double> Numbers;
    for (int Input : Left.Inputs)
    {
        const auto *Known = KnownConstant(Input);
        if (!Known || Known->Kind != ConstantKind::Number)
            return false;
        Numbers.push_back(Known->Number);
    }
    for (int Input : Left.Inputs)
        Confirm(Input, true);

    const bool IsPrepare = Left.Kind == Opcode::NumericForPrepare;
    const double Limit = Numbers[0], Step = Numbers[1], Counter = Numbers[2] + (IsPrepare ? 0 : Step);
    const bool HasRound = Step > 0 ? Counter <= Limit : Limit <= Counter;
    Current.Callee.Values[Left.Outputs.back()] = Values.FromConstant(MakeNumber(Counter));
    Current.CalleeNode = HasRound == IsPrepare ? Current.CalleeNode + 1 : Left.Target;
    return true;
}

std::optional<bool> FunctionMatcher::KnownBranch(const Operation &Branch) const
{
    if (Branch.Kind == Opcode::JumpIf)
    {
        const auto IsTrue = KnownTruth(Branch.Inputs[0]);
        return IsTrue ? std::optional(*IsTrue != Branch.IsInverted) : std::nullopt;
    }
    const auto *Left = KnownConstant(Branch.Inputs[0]);
    const auto *Right = KnownConstant(Branch.Inputs.back());
    const auto *Compared = Left ? Left : Right;
    const bool IsFalsyCheck = Branch.Kind == Opcode::JumpIfEqual && Compared && !IsTruthy(*Compared);
    if (IsFalsyCheck && KnownTruth(Branch.Inputs[Left ? 1 : 0]) == true)
        return Branch.IsInverted;
    if (!Left || !Right)
        return std::nullopt;
    const auto IsTrue = CompareConstants(Branch.Kind, *Left, *Right);
    return IsTrue ? std::optional(*IsTrue != Branch.IsInverted) : std::nullopt;
}

bool FunctionMatcher::HasSameLine(unsigned CalleeNode, unsigned CallerNode) const
{
    if (Callee.Proto.Lines.empty() || Caller.Proto.Lines.empty())
        return true;
    const unsigned Left = LineOf(Callee.Proto, CalleeNode);
    const unsigned Right = LineOf(Caller.Proto, CallerNode);
    return Left == Right || Left == 0 || Right == 0;
}

bool FunctionMatcher::HasSameUpvalues(const Position &Current)
{
    for (std::size_t Index = 0; Index < Upvalues.size(); ++Index)
    {
        const auto &Source = Upvalues[Index];
        if (Source.Where == UpvalueSource::Place::Nowhere || !Source.CanChange)
            continue;
        const int Other = Source.Where == UpvalueSource::Place::Register ? Current.Caller.Values[Source.Index]
                                                                         : Current.Caller.Upvalues[Source.Index];
        if (!IsSame(Current.Callee.Upvalues[Index], Other))
            return false;
    }
    return true;
}

void FunctionMatcher::ForgetSharedValues(Position &Current)
{
    for (unsigned Register = 0; Register < Caller.Proto.StackSize; ++Register)
        if (SharedRegisters.test(Register))
            Current.Caller.Values[Register] = Values.New();
    for (int &Value : Current.Caller.Upvalues)
        Value = Values.New();
    for (std::size_t Index = 0; Index < Upvalues.size(); ++Index)
    {
        const auto &Source = Upvalues[Index];
        if (Source.Where == UpvalueSource::Place::Upvalue)
            Current.Callee.Upvalues[Index] = Current.Caller.Upvalues[Source.Index];
        else if (Source.Where == UpvalueSource::Place::Register && Source.CanChange)
            Current.Callee.Upvalues[Index] = Current.Caller.Values[Source.Index];
        else if (Source.Where == UpvalueSource::Place::Nowhere)
            Current.Callee.Upvalues[Index] = Values.New();
    }
}

// Tables that are created with their values

bool FunctionMatcher::HasSameFields(const Operation &Left, const Operation &Right)
{
    return std::ranges::equal(
        Left.Fields, Right.Fields, [](const TemplateField &First, const TemplateField &Second)
        { return First.Key == Second.Key && (First.Value == Second.Value || First.Value == MatchValues::Unknown); });
}

bool FunctionMatcher::HasSameReadyFields(const Position &Left, const Position &Right)
{
    return Left.ReadyFields == Right.ReadyFields &&
           std::ranges::all_of(Left.ReadyFields,
                               [&](const ReadyField &Ready)
                               {
                                   return std::ranges::equal(
                                       Left.Callee.Values, Right.Callee.Values, [&](int First, int Second)
                                       { return (First == Ready.Table) == (Second == Ready.Table); });
                               });
}

bool FunctionMatcher::UseReadyField(Position &Current, const Operation &Left, bool &IsUsed)
{
    if (Left.Kind != Opcode::SetTable)
        return true;
    const auto Ready =
        std::ranges::find_if(Current.ReadyFields, [&](const ReadyField &Known)
                             { return Known.Table == Left.Inputs[1] && Known.Field.Key == Left.Inputs[2]; });
    if (Ready == Current.ReadyFields.end())
        return true;
    IsUsed = true;
    if (!IsSame(Left.Inputs[0], Ready->Field.Value))
        return false;
    Current.ReadyFields.erase(Ready);
    ++Current.CalleeNode;
    return true;
}

bool FunctionMatcher::HidesReadyTables(const Position &Current, const Operation &Left) const
{
    return std::ranges::all_of(Current.ReadyFields,
                               [&](const ReadyField &Ready)
                               {
                                   for (std::size_t Index = 0; Index < Left.Inputs.size(); ++Index)
                                   {
                                       const bool IsChangedTable = Left.Kind == Opcode::SetTable && Index == 1;
                                       if (!IsChangedTable && Contains(Left.Inputs[Index], Ready.Table))
                                           return false;
                                   }
                                   return std::ranges::none_of(Current.Callee.Upvalues,
                                                               [&](int Value) { return Contains(Value, Ready.Table); });
                               });
}

bool FunctionMatcher::Contains(int Value, int Table) const
{
    if (Value == Table)
        return true;
    const auto *Term = Values.TermOf(Value);
    return Term && (Contains(Term->Left, Table) || Contains(Term->Right, Table));
}

// Comparing values

int FunctionMatcher::Resolve(int Value) const
{
    if (!MatchValues::IsParameter(Value))
        return Value;
    const int Bound = Bindings[MatchValues::IndexOf(Value)].Value;
    return Bound == MatchValues::Unknown ? Value : Bound;
}

const Constant *FunctionMatcher::KnownConstant(int Value) const
{
    return Values.ConstantOf(Resolve(Value));
}

std::optional<bool> FunctionMatcher::KnownTruth(int Value) const
{
    const int Known = Resolve(Value);
    if (MatchValues::IsParameter(Known))
        return Bindings[MatchValues::IndexOf(Known)].IsTrue;
    const auto *Found = Values.ConstantOf(Known);
    return Found ? std::optional(IsTruthy(*Found)) : std::nullopt;
}

bool FunctionMatcher::HasSimpleTruth(int Value) const
{
    const auto *Known = KnownConstant(Value);
    return !Known || Known->Kind <= ConstantKind::Boolean;
}

bool FunctionMatcher::IsSame(int Left, int Right)
{
    const int Known = Resolve(Left);
    if (Known == MatchValues::Unknown || Right == MatchValues::Unknown)
        return false;
    if (Known == Right)
    {
        Confirm(Left, true);
        return true;
    }
    if (MatchValues::IsParameter(Known))
    {
        if (!MatchValues::IsAtStart(Right) && !Values.ConstantOf(Right))
            return false;
        auto &Bound = Bindings[MatchValues::IndexOf(Known)];
        if (Bound.IsTrue && KnownTruth(Right) != Bound.IsTrue)
            return false;
        Bound = {Right, false, true, std::nullopt};
        return true;
    }
    const auto *LeftTerm = Values.TermOf(Known);
    const auto *RightTerm = Values.TermOf(Right);
    if (!LeftTerm || !RightTerm || LeftTerm->Op != RightTerm->Op)
        return false;
    const auto First = *LeftTerm, Second = *RightTerm;
    return IsSame(First.Left, Second.Left) && (First.Op == Opcode::Not || IsSame(First.Right, Second.Right));
}

bool FunctionMatcher::AreSame(const std::vector<int> &Left, const std::vector<int> &Right)
{
    return std::ranges::equal(Left, Right, [&](int First, int Second) { return IsSame(First, Second); });
}

bool FunctionMatcher::HasSameInputs(const Operation &Left, const Operation &Right)
{
    if (Left.Kind != Opcode::JumpIfEqual)
        return AreSame(Left.Inputs, Right.Inputs);
    const auto Before = Bindings;
    if (AreSame(Left.Inputs, Right.Inputs))
        return true;
    Bindings = Before;
    return AreSame(Left.Inputs, {Right.Inputs[1], Right.Inputs[0]});
}

void FunctionMatcher::Confirm(int Value, bool IsProof)
{
    if (IsProof && MatchValues::IsParameter(Value))
        Bindings[MatchValues::IndexOf(Value)].IsConfirmed = true;
}

// Joining paths

FunctionMatcher::Arrival FunctionMatcher::Arrive(const Position &Current)
{
    const NodePair Nodes{Current.CalleeNode, Current.CallerNode};
    auto [Known, IsNew] = Visited.try_emplace(Nodes, Current);
    if (IsNew)
        return Arrival::New;
    return Join(Known->second, Current) ? Arrival::Changed : Arrival::Known;
}

bool FunctionMatcher::Join(Position &Known, const Position &Current)
{
    struct Pair
    {
        int *Old;
        int Left;
        int Right;
    };

    const auto &CalleeLive = Callee.Flow.LiveIn[Known.CalleeNode];
    const auto &CallerLive = Caller.Flow.LiveIn[Known.CallerNode];
    std::vector<Pair> Pairs;
    std::map<std::pair<int, int>, int> NewValues;
    std::set<int> Taken;
    bool HasChanged = false;
    auto JoinValue = [&](int &Old, int New, bool IsLive)
    {
        const int Left = Resolve(Old), Right = Resolve(New);
        if (Left == Right)
            Taken.insert(Left);
        else if (!IsLive || Left == MatchValues::Unknown)
            Old = MatchValues::Unknown;
        else if (Right == MatchValues::Unknown)
        {
            Old = MatchValues::Unknown;
            HasChanged = true;
        }
        else
            Pairs.push_back({&Old, Left, Right});
    };
    for (unsigned Register = 0; Register < Known.Callee.Values.size(); ++Register)
        JoinValue(Known.Callee.Values[Register], Current.Callee.Values[Register], CalleeLive.test(Register));
    for (unsigned Register = 0; Register < Known.Caller.Values.size(); ++Register)
        JoinValue(Known.Caller.Values[Register], Current.Caller.Values[Register],
                  CallerLive.test(Register) || SharedRegisters.test(Register));
    for (std::size_t Index = 0; Index < Known.Callee.Upvalues.size(); ++Index)
        JoinValue(Known.Callee.Upvalues[Index], Current.Callee.Upvalues[Index], true);
    for (std::size_t Index = 0; Index < Known.Caller.Upvalues.size(); ++Index)
        JoinValue(Known.Caller.Upvalues[Index], Current.Caller.Upvalues[Index], true);
    if (Known.Callee.Open.Register != Current.Callee.Open.Register ||
        Known.Callee.Open.Values != Current.Callee.Open.Values)
    {
        HasChanged |= !Known.Callee.Open.Values.empty();
        Known.Callee.Open = {};
    }
    if (Known.Caller.Open.Register != Current.Caller.Open.Register ||
        Known.Caller.Open.Values != Current.Caller.Open.Values)
    {
        HasChanged |= !Known.Caller.Open.Values.empty();
        Known.Caller.Open = {};
    }

    auto &OldJoined = Joined[{Known.CalleeNode, Known.CallerNode}];
    for (const auto &[Old, Left, Right] : Pairs)
    {
        auto [Found, IsNew] = NewValues.try_emplace({Left, Right}, Left);
        if (IsNew && (!OldJoined.contains(Left) || !Taken.insert(Left).second))
        {
            Found->second = Values.New();
            OldJoined.insert(Found->second);
            HasChanged = true;
        }
        *Old = Found->second;
    }
    return HasChanged;
}

// Finding the end

std::optional<InlinedCall> FunctionMatcher::FindEnd(unsigned First)
{
    std::optional<InlinedCall> Best;
    const auto OldBindings = Bindings;
    for (unsigned End : PossibleEnds())
    {
        Bindings = OldBindings;
        auto Found = End > First ? EndAt(First, End) : std::nullopt;
        if (Found && (!Best || Found->UsedResults.count() > Best->UsedResults.count()))
            Best = std::move(Found);
    }
    return Best;
}

std::set<unsigned> FunctionMatcher::PossibleEnds()
{
    std::set<unsigned> Ends;
    for (const auto &[Nodes, Point] : Returns)
    {
        const unsigned MaxSteps = unsigned(Point.Values.size()) + MaxMissingResults +
                                  (IsSilent ? unsigned(Callee.Proto.Instructions.size()) : 0);
        unsigned Node = Point.At.CallerNode;
        for (unsigned Step = 0; Step <= MaxSteps && Node < Caller.Proto.Instructions.size(); ++Step)
        {
            Ends.insert(Node);
            const auto &Instr = Caller.Proto.Instructions[Node];
            if (!IsQuiet(Instr.Op) || !IsCalleeLine(Node))
                break;
            Node = Instr.JumpTarget() >= 0 && !IsFastCall(Instr.Op) ? TargetNode(Caller.Proto, Instr) : Node + 1;
        }
    }
    return Ends;
}

bool FunctionMatcher::IsCalleeLine(unsigned CallerNode) const
{
    if (Callee.Proto.Lines.empty() || Caller.Proto.Lines.empty())
        return true;
    return std::ranges::find(Callee.Proto.Lines, LineOf(Caller.Proto, CallerNode)) != Callee.Proto.Lines.end();
}

bool FunctionMatcher::IsFollowedByCallee(unsigned End) const
{
    const auto &Code = Caller.Proto.Instructions;
    while (End < Code.size() && IsQuiet(Code[End].Op) && !IsJump(Code[End].Op))
        ++End;
    return End < Code.size() && !Callee.Proto.Lines.empty() && IsCalleeLine(End);
}

std::optional<InlinedCall> FunctionMatcher::EndAt(unsigned First, unsigned End)
{
    auto IsInside = [&](unsigned Node)
    {
        return Node >= First && Node < End;
    };
    if (!std::ranges::all_of(CoveredNodes, IsInside))
        return std::nullopt;

    std::vector<bool> IsCovered(End - First);
    for (unsigned Node : CoveredNodes)
        IsCovered[Node - First] = true;
    std::vector<ReturnPoint> Points;
    std::set<unsigned> LastNodes;
    for (const auto &[Nodes, Point] : Returns)
    {
        Points.push_back(Point);
        std::vector<unsigned> Path;
        LastNodes.insert(Point.At.CallerNode - 1);
        if (!RunToEnd(Points.back().At, First, End, Path))
            return std::nullopt;
        if (!std::ranges::all_of(Path, IsInside))
            return std::nullopt;
        for (unsigned Node : Path)
            IsCovered[Node - First] = true;
        LastNodes.insert(Path.begin(), Path.end());
    }
    if (!IsClosed(First, IsCovered) || !HasSameFinalUpvalues(Points, First, IsCovered))
        return std::nullopt;

    RegisterSet Written, WrittenEarly;
    InlinedCall Call;
    Call.First = First;
    Call.End = End;
    for (unsigned Node = First; Node < End; ++Node)
    {
        const auto &Instr = Caller.Proto.Instructions[Node];
        if (!IsCovered[Node - First])
            continue;
        Call.OperationCount += IsQuiet(Instr.Op) || Instr.Op == Opcode::Return ? 0 : 1;
        for (unsigned Register : WrittenRegisters(Instr, Caller.Proto))
        {
            Written.set(Register);
            if (!LastNodes.contains(Node))
                WrittenEarly.set(Register);
        }
    }

    std::vector<unsigned> Changed;
    for (unsigned Register = 0; Register < Caller.Proto.StackSize; ++Register)
    {
        const bool IsShared = SharedRegisters.test(Register);
        if (!Written.test(Register) || (!IsShared && !Caller.Flow.LiveIn[End].test(Register)))
            continue;
        const auto Source = std::ranges::find_if(
            Upvalues, [&](const UpvalueSource &Upvalue)
            { return Upvalue.Where == UpvalueSource::Place::Register && Upvalue.Index == Register; });
        const auto Index = std::size_t(Source - Upvalues.begin());
        const bool IsUnchanged =
            std::ranges::all_of(Points,
                                [&](const ReturnPoint &Point)
                                {
                                    const int Value = Point.At.Caller.Values[Register];
                                    return Source == Upvalues.end()
                                               ? !IsShared && Value == MatchValues::AtStart(Register)
                                               : IsSame(Point.At.Callee.Upvalues[Index], Value);
                                });
        if (IsUnchanged)
            continue;
        if (IsShared && WrittenEarly.test(Register))
            return std::nullopt;
        Changed.push_back(Register);
    }
    if (!FindResults(Call, Points, Changed) || !FindArguments(Call))
        return std::nullopt;
    return Call;
}

bool FunctionMatcher::RunToEnd(Position &At, unsigned First, unsigned End, std::vector<unsigned> &Path)
{
    const auto &Code = Caller.Proto.Instructions;
    const unsigned Goal = FinalTarget(End);
    for (unsigned Step = 0; Step < MaxQuietSteps; ++Step)
    {
        const unsigned Node = At.CallerNode;
        if (Node == End)
            return true;
        if (Node < First || Node > End)
            return FinalTarget(Node) == Goal;
        const auto &Instr = Code[Node];
        if (Instr.Op == Opcode::Return)
        {
            Path.push_back(Node);
            return Code[Goal].Op == Opcode::Return && Instr.B != 0 && Instr.A == Code[Goal].A &&
                   Instr.B == Code[Goal].B;
        }
        if (!IsQuiet(Instr.Op))
            return false;
        if (!RunOnce(Caller, At.Caller, At.CallerNode, &Path))
            return false;
    }
    return false;
}

unsigned FunctionMatcher::FinalTarget(unsigned Node) const
{
    const auto &Code = Caller.Proto.Instructions;
    for (unsigned Step = 0; Step < MaxQuietSteps && IsJump(Code[Node].Op); ++Step)
        Node = TargetNode(Caller.Proto, Code[Node]);
    return Node;
}

bool FunctionMatcher::IsClosed(unsigned First, const std::vector<bool> &IsCovered) const
{
    const unsigned End = First + unsigned(IsCovered.size());
    for (unsigned Node = First; Node < End; ++Node)
    {
        if (!IsCovered[Node - First])
        {
            if (Caller.Flow.IsReachable(Node))
                return false;
            continue;
        }
        if (Node == First)
            continue;
        for (unsigned Before : Caller.Flow.Predecessors[Node])
            if ((Before < First || Before >= End) && Caller.Flow.IsReachable(Before))
                return false;
    }
    return true;
}

bool FunctionMatcher::HasSameFinalUpvalues(const std::vector<ReturnPoint> &Points, unsigned First,
                                           const std::vector<bool> &IsCovered)
{
    std::set<unsigned> Shared;
    for (std::size_t Index = 0; Index < Upvalues.size(); ++Index)
    {
        if (Upvalues[Index].Where != UpvalueSource::Place::Upvalue)
            continue;
        Shared.insert(Upvalues[Index].Index);
        for (const auto &Point : Points)
            if (!IsSame(Point.At.Callee.Upvalues[Index], Point.At.Caller.Upvalues[Upvalues[Index].Index]))
                return false;
    }
    for (std::size_t Index = 0; Index < Upvalues.size(); ++Index)
        if (Upvalues[Index].Where == UpvalueSource::Place::Register)
            for (const auto &Point : Points)
                if (!IsSame(Point.At.Callee.Upvalues[Index], Point.At.Caller.Values[Upvalues[Index].Index]) &&
                    Point.At.Callee.Upvalues[Index] != Start.Callee.Upvalues[Index])
                    return false;
    for (unsigned Offset = 0; Offset < IsCovered.size(); ++Offset)
    {
        const auto &Instr = Caller.Proto.Instructions[First + Offset];
        if (IsCovered[Offset] && Instr.Op == Opcode::SetUpvalue && !Shared.contains(Instr.B))
            return false;
    }
    return true;
}

bool FunctionMatcher::FindResults(InlinedCall &Call, const std::vector<ReturnPoint> &Points,
                                  const std::vector<unsigned> &Changed)
{
    if (Changed.empty())
        return true;
    std::size_t MaxResults = 1;
    for (const auto &Point : Points)
        MaxResults = std::max(MaxResults, Point.Values.size());
    const int Nil = Values.FromConstant({});

    const auto OldBindings = Bindings;
    for (unsigned Skipped = 0; Skipped < MaxResults && Skipped <= Changed[0]; ++Skipped)
    {
        Bindings = OldBindings;
        const unsigned FirstResult = Changed[0] - Skipped;
        const bool Fits = std::ranges::all_of(
            Points,
            [&](const ReturnPoint &Point)
            {
                return std::ranges::all_of(
                    Changed,
                    [&](unsigned Register)
                    {
                        const unsigned Index = Register - FirstResult;
                        const bool IsMissing = Index >= Point.Values.size();
                        return !(IsMissing && (Point.IsOpen || Index >= MaxResults + MaxMissingResults)) &&
                               IsSame(IsMissing ? Nil : Point.Values[Index], Point.At.Caller.Values[Register]);
                    });
            });
        if (!Fits)
            continue;
        Call.FirstResult = FirstResult;
        Call.ResultCount = Changed.back() - FirstResult + 1;
        for (unsigned Register : Changed)
            Call.UsedResults.set(Register - FirstResult);
        return true;
    }
    return false;
}

bool FunctionMatcher::FindArguments(InlinedCall &Call) const
{
    for (const auto &Bound : Bindings)
    {
        Argument Added;
        if (Bound.IsGuess && !Bound.IsConfirmed)
            return false;
        if (MatchValues::IsAtStart(Bound.Value))
        {
            Added.Source = Argument::Kind::Register;
            Added.Register = MatchValues::IndexOf(Bound.Value);
        }
        else if (const auto *Value = Values.ConstantOf(Bound.Value))
        {
            Added.Source = Argument::Kind::Constant;
            Added.Value = *Value;
        }
        else if (Bound.IsTrue == true)
        {
            Added.Source = Argument::Kind::Constant;
            Added.Value.Kind = ConstantKind::Boolean;
            Added.Value.Index = 1;
        }
        Call.Arguments.push_back(std::move(Added));
    }
    while (!Call.Arguments.empty() && (Call.Arguments.back().Source == Argument::Kind::Unused ||
                                       (Call.Arguments.back().Source == Argument::Kind::Constant &&
                                        Call.Arguments.back().Value.Kind == ConstantKind::Nil)))
        Call.Arguments.pop_back();
    return true;
}
}
