#include "ValueBuilder.hpp"

#include "ExpressionSimplifier.hpp"
#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "StatementCleanup.hpp"

#include <algorithm>
#include <map>

namespace Astra
{
namespace
{
constexpr unsigned MaxCleanupPasses = 8;
constexpr unsigned MaxDepth = 24;
constexpr std::size_t MaxValueLength = 4096;
constexpr std::size_t MaxChoiceLength = 110;
constexpr std::size_t MaxCopiedLength = 60;

bool IsCalculation(const Instruction &Instr)
{
    switch (Instr.Op)
    {
    case Opcode::SetGlobal:
    case Opcode::SetUpvalue:
    case Opcode::CloseUpvalues:
    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
    case Opcode::NewClass:
    case Opcode::NewClassMember:
    case Opcode::Return:
    case Opcode::ComparePrototype:
    case Opcode::Break:
        return false;
    case Opcode::Call:
    case Opcode::CallFeedback:
        return Instr.C != 1;
    default:
        return !IsLoopInstruction(Instr.Op);
    }
}

// Building one value from its tests

class ValueReader
{
public:
    ValueReader(ValueBuilder &Builder, FunctionState &Function, const InstructionTranslator &Translator,
                StatementList &Before)
        : Builder(Builder), Function(Function), Translator(Translator), Flow(Function.Flow), Before(Before),
          Graph(Function.Program.Budget)
    {
    }

    std::optional<Statement> Build(unsigned FirstNode, unsigned EndNode, bool IsNested)
    {
        First = FirstNode;
        End = EndNode;
        if (!FindResult() || !ReadParts())
            return std::nullopt;
        if (!IsNested && !LooksLikeValue())
            return std::nullopt;
        ConnectParts();

        auto Written = Graph.Write(Parts.front().GraphNode, MaxValueLength);
        if (!Written)
            return std::nullopt;
        std::string Text = SimplifyValue(Written->Text);
        if (EarlierLiteral != None && MentionsResult(Text))
            return std::nullopt;
        const std::size_t Length = Function.Program.LengthWithNames(Text);
        bool IsTooLong = (Written->HasCopies && Length > MaxCopiedLength) ||
                         ((Written->HasChoice || IsSingleTest()) && Length > MaxChoiceLength);
        if (IsTooLong)
            return std::nullopt;
        return MakeResult(std::move(Text));
    }

private:
    enum class Content
    {
        Unchanged,
        Tested,
        Literal,
        Other
    };

    struct ResultState
    {
        Content Kind = Content::Unchanged;
        std::string Text;

        bool operator==(const ResultState &) const = default;
    };

    struct Part
    {
        unsigned FirstNode;
        unsigned GraphNode;
        bool IsTest;
        unsigned WhenTrue = None;
        unsigned WhenFalse = None;
        unsigned TrueResult = 0;
        unsigned FalseResult = 0;
    };

    ValueBuilder &Builder;
    FunctionState &Function;
    const InstructionTranslator &Translator;
    const ControlFlow &Flow;
    StatementList &Before;
    DecisionGraph Graph;

    unsigned First = 0;
    unsigned End = 0;
    unsigned Register = 0;
    unsigned Result = None;
    unsigned ResultPc = 0;
    std::string ResultText;

    std::vector<Part> Parts;
    std::map<unsigned, ResultState> StateAt;
    std::size_t EarlierLiteral = None;
    bool HasTestedValue = false;
    bool HasPresetLiteral = false;
    bool TestsEarlierValue = false;

    // The variable that gets the value

    bool FindResult()
    {
        for (unsigned Node = First; Node < End; ++Node)
        {
            const auto &Instr = Function.Proto.Instructions[Node];
            for (unsigned Written : WrittenRegisters(Instr, Function.Proto))
            {
                if (!Flow.LiveIn[End].test(Written))
                    continue;
                if (Result != None && Written != Register)
                    return false;
                Register = Written;
                Result = Function.Symbols.Before(End, Written);
                if (Function.Symbols.After(Node, Written) == Result)
                    ResultPc = Instr.Pc;
            }
        }
        if (Result == None || !Function.IsStable(Result))
            return false;
        ResultText = SymbolPlaceholder(Result);
        return true;
    }

    bool MentionsResult(const std::string &Text) const
    {
        return Text.find(ResultText) != std::string::npos;
    }

    bool FindEarlierLiteral()
    {
        for (std::size_t Index = Before.size(); Index-- > 0;)
        {
            const auto &Current = Before[Index];
            if (Current.Kind != StatementKind::Assign && Current.Kind != StatementKind::Raw)
                return false;
            if (!MentionsSymbol(Current, Result))
                continue;
            if (Current.Kind != StatementKind::Assign || Current.Targets.size() != 1 || !IsLiteral(Current.Text) ||
                !Current.OuterVariables.empty())
                return false;
            EarlierLiteral = Index;
            return true;
        }
        return false;
    }

    // Reading the parts

    bool ReadParts()
    {
        StateAt[First] = {};
        unsigned Node = First;
        while (Node < End)
        {
            if (!Flow.IsReachable(Node))
            {
                ++Node;
                continue;
            }
            auto State = StateAt.find(Node);
            auto Code = Builder.Read(Node, End, Node == First);
            if (!Code || State == StateAt.end())
                return false;
            Node = Code->LastNode + 1;
            if (!(Code->EndsWithTest ? ReadTest(*Code, State->second) : ReadValue(*Code, State->second)))
                return false;
        }
        return true;
    }

    std::optional<std::string> Reduce(StatementList Statements, const std::string &Text, const ResultState &State)
    {
        auto Reduced = Builder.Reduce(std::move(Statements), Text);
        if (Reduced && State.Kind != Content::Unchanged && MentionsResult(*Reduced))
            return std::nullopt;
        return Reduced;
    }

    bool ReadTest(Calculation &Code, ResultState State)
    {
        const auto &Jump = Function.Proto.Instructions[Code.LastNode];
        JumpTest Test = Translator.ReadTest(Jump);
        bool IsPlainTest = Jump.Op == Opcode::JumpIf || Jump.Op == Opcode::JumpIfNot;
        bool TestsResult = IsPlainTest && Function.ReadSymbol(Jump.A, Jump.Pc) == Result;
        auto &Statements = Code.Statements;
        auto Stored = std::find_if(Statements.begin(), Statements.end(),
                                   [&](const Statement &Current) { return MentionsSymbol(Current, Result); });

        const ResultState StateBefore = State;
        if (TestsResult)
        {
            TestsEarlierValue |= Code.FirstNode == First && Statements.empty();
            State = {Content::Tested, {}};
        }
        else if (Stored != Statements.end() && Stored->Targets == std::vector<unsigned>{Result})
        {
            if (!IsLiteral(Stored->Text))
                return false;
            State = {Content::Literal, Stored->Text};
            Statements.erase(Stored);
            HasPresetLiteral = true;
        }

        auto Text = Reduce(std::move(Statements), Test.Text, StateBefore);
        if (!Text)
            return false;
        if (State.Kind == Content::Literal && MentionsResult(*Text))
            return false;

        Part Current{Code.FirstNode, 0, true};
        Current.GraphNode = Graph.AddTest(*Text, Test.IsBoolean || IsBooleanExpression(*Text));
        unsigned Taken = Function.NodeAt(unsigned(Jump.JumpTarget()));
        unsigned Next = Code.LastNode + 1;
        if (!Builder.IsUnusedAfter(Code, Taken, Result) || !Builder.IsUnusedAfter(Code, Next, Result))
            return false;
        Current.WhenTrue = Test.JumpsWhenTrue ? Taken : Next;
        Current.WhenFalse = Test.JumpsWhenTrue ? Next : Taken;
        if (!GoTo(Current.WhenTrue, State, Current.TrueResult) || !GoTo(Current.WhenFalse, State, Current.FalseResult))
            return false;
        Parts.push_back(Current);
        return true;
    }

    bool ReadValue(Calculation &Code, const ResultState &State)
    {
        const auto &Last = Function.Proto.Instructions[Code.LastNode];
        unsigned Next = Last.JumpTarget() >= 0 ? Function.NodeAt(unsigned(Last.JumpTarget())) : Code.LastNode + 1;
        if (Next != End || !Builder.IsUnusedAfter(Code, End, Result))
            return false;

        Part Current{Code.FirstNode, 0, false};
        if (Code.Statements.empty())
        {
            if (!GoTo(End, State, Current.GraphNode))
                return false;
        }
        else
        {
            auto Text = Reduce(std::move(Code.Statements), ResultText, State);
            if (!Text || *Text == ResultText)
                return false;
            Current.GraphNode = IsLiteral(*Text) ? Graph.AddLiteral(*Text) : Graph.AddValue(*Text);
        }
        Parts.push_back(Current);
        return true;
    }

    bool GoTo(unsigned Node, const ResultState &State, unsigned &GraphNode)
    {
        if (Node != End)
        {
            const ResultState Passed = State.Kind == Content::Tested ? ResultState{Content::Other, {}} : State;
            auto [Known, IsNew] = StateAt.emplace(Node, Passed);
            if (!IsNew && !(Known->second == Passed))
                Known->second = {Content::Other, {}};
            return true;
        }
        switch (State.Kind)
        {
        case Content::Tested:
            HasTestedValue = true;
            GraphNode = DecisionGraph::TestedValue;
            return true;
        case Content::Literal:
            GraphNode = Graph.AddLiteral(State.Text);
            return true;
        case Content::Unchanged:
            if (EarlierLiteral == None && !FindEarlierLiteral())
                return false;
            GraphNode = Graph.AddLiteral(Before[EarlierLiteral].Text);
            return true;
        default:
            return false;
        }
    }

    // Writing the value

    void ConnectParts()
    {
        std::map<unsigned, unsigned> GraphNodes;
        for (const auto &Current : Parts)
            GraphNodes[Current.FirstNode] = Current.GraphNode;
        for (const auto &Current : Parts)
            if (Current.IsTest)
                Graph.SetResults(Current.GraphNode,
                                 Current.WhenTrue == End ? Current.TrueResult : GraphNodes[Current.WhenTrue],
                                 Current.WhenFalse == End ? Current.FalseResult : GraphNodes[Current.WhenFalse]);
    }

    bool IsSingleTest() const
    {
        return std::count_if(Parts.begin(), Parts.end(), [](const Part &Current) { return Current.IsTest; }) == 1;
    }

    bool HasSharedPart() const
    {
        return std::any_of(Parts.begin() + 1, Parts.end(),
                           [&](const Part &Current) { return Flow.Predecessors[Current.FirstNode].size() > 1; });
    }

    bool HasComparisonResult() const
    {
        const auto &Instructions = Function.Proto.Instructions;
        return std::any_of(Instructions.begin() + First, Instructions.begin() + End,
                           [](const Instruction &Instr) { return Instr.Op == Opcode::LoadBoolean && Instr.C != 0; });
    }

    bool IsAssignedJustBefore() const
    {
        return !Before.empty() && Before.back().Kind == StatementKind::Assign &&
               Before.back().Targets == std::vector<unsigned>{Result} && Before.back().OuterVariables.empty() &&
               !Before.back().IsTableConstructor;
    }

    bool LooksLikeValue() const
    {
        if (HasPresetLiteral || HasSharedPart() || HasComparisonResult())
            return true;
        if (!IsSingleTest())
            return HasTestedValue;
        if (TestsEarlierValue)
            return IsAssignedJustBefore();
        return EarlierLiteral != None && !Function.Settings.PreserveRegisters && IsPresetByComparison();
    }

    bool IsPresetByComparison() const
    {
        const std::string &Literal = Before[EarlierLiteral].Text;
        const auto &Jump = Function.Proto.Instructions[First];
        bool IsComparison = Jump.Op != Opcode::JumpIf && Jump.Op != Opcode::JumpIfNot;
        const Part &Test = Parts.front();
        const std::string Skipped = Test.WhenTrue == End ? "true" : "false";
        return IsComparison && Literal == Skipped;
    }

    std::optional<Statement> MakeResult(std::string Text)
    {
        if (EarlierLiteral != None)
            Before.erase(Before.begin() + std::ptrdiff_t(EarlierLiteral));
        else if (TestsEarlierValue && IsAssignedJustBefore() && CountOccurrences(Text, ResultText, 2) == 1)
        {
            ReplaceAll(Text, ResultText, "(" + RemoveOuterParentheses(Before.back().Text) + ")");
            Before.pop_back();
        }
        return Function.AssignRegister(Register, ResultPc, "(" + Text + ")");
    }
};
}

ValueBuilder::ValueBuilder(FunctionState &Function, InstructionTranslator &Translator)
    : Function(Function), Translator(Translator), Proto(Function.Proto), Flow(Function.Flow)
{
}

// Finding a value

bool ValueBuilder::HasOnlyCalculations(unsigned FirstNode, unsigned EndNode) const
{
    for (unsigned Node = FirstNode; Node < EndNode; ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        Function.Program.Budget.Spend();
        if (!IsCalculation(Instr))
            return false;
        if (int Target = Instr.JumpTarget(); Target >= 0)
            if (Target <= int(Instr.Pc) || Function.NodeAt(unsigned(Target)) > EndNode)
                return false;
        if (Node == FirstNode)
            continue;
        for (unsigned Previous : Flow.Predecessors[Node])
            if (Previous < FirstNode || Previous >= Node)
                return false;
    }
    return true;
}

bool ValueBuilder::Build(unsigned &Node, unsigned Limit, StatementList &Statements, bool IsNested)
{
    const int End = Flow.PostDominators[Node];
    if (End <= int(Node) || unsigned(End) > Limit || unsigned(End) >= Proto.Instructions.size() || Depth >= MaxDepth)
        return false;
    if ((IsNested && unsigned(End) == Limit) || !HasOnlyCalculations(Node, unsigned(End)))
        return false;

    ++Depth;
    auto Assignment = ValueReader(*this, Function, Translator, Statements).Build(Node, unsigned(End), IsNested);
    --Depth;
    if (!Assignment)
        return false;
    Statements.push_back(std::move(*Assignment));
    Node = unsigned(End);
    return true;
}

// Reading code without branches

std::optional<Calculation> ValueBuilder::Read(unsigned FirstNode, unsigned Limit, bool IsFirst)
{
    auto Code = ReadUntilTest(FirstNode, Limit, IsFirst);
    if (Code && !Translator.HasUnfinishedCall())
        return Code;
    Translator.ForgetUnfinishedCall();
    return std::nullopt;
}

std::optional<Calculation> ValueBuilder::ReadUntilTest(unsigned FirstNode, unsigned Limit, bool IsFirst)
{
    Calculation Code{FirstNode, FirstNode, false, {}};
    unsigned EntryNode = FirstNode;
    for (unsigned Node = FirstNode; Node < Limit;)
    {
        const auto &Instr = Proto.Instructions[Node];
        const auto &Previous = Flow.Predecessors[Node];
        Function.Program.Budget.Spend();
        if (Node != EntryNode && (Previous.size() != 1 || Previous[0] + 1 != Node))
            return std::nullopt;

        Code.LastNode = Node;
        if (IsConditionalJump(Instr.Op))
        {
            if (!IsFirst && Build(Node, Limit, Code.Statements, true))
            {
                EntryNode = Node;
                continue;
            }
            Code.EndsWithTest = true;
            break;
        }
        if (IsJump(Instr.Op))
            break;
        if (!IsCalculation(Instr))
            return std::nullopt;
        Translator.Translate(Instr, Code.Statements);
        if (Instr.JumpTarget() >= 0)
            break;
        ++Node;
    }
    return Code;
}

std::optional<std::string> ValueBuilder::Reduce(StatementList Statements, const std::string &Text)
{
    if (Statements.empty())
        return Text;
    Statements.push_back(MakeStatement(StatementKind::Raw, Text));
    for (unsigned Pass = 0; Pass < MaxCleanupPasses; ++Pass)
        if (!CleanUpStatements(Function, Statements))
            break;

    if (Statements.size() == 1 && Statements[0].Kind == StatementKind::Raw)
        return Statements[0].Text;
    bool IsAssigned = Statements.size() == 2 && Statements[0].Kind == StatementKind::Assign &&
                      Statements[0].Targets.size() == 1 && Statements[1].Text == Text &&
                      Text == SymbolPlaceholder(Statements[0].Targets[0]);
    if (IsAssigned)
        return Statements[0].Text;
    return std::nullopt;
}

bool ValueBuilder::IsUnusedAfter(const Calculation &Code, unsigned Next, unsigned ResultSymbol) const
{
    for (unsigned Node = Code.FirstNode; Node <= Code.LastNode; ++Node)
        for (unsigned Register : WrittenRegisters(Proto.Instructions[Node], Proto))
            if (Flow.LiveIn[Next].test(Register) && Function.Symbols.Before(Next, Register) != ResultSymbol)
                return false;
    return true;
}
}
