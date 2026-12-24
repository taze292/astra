#include "RegionBuilder.hpp"

#include "ExpressionSimplifier.hpp"
#include "ExpressionText.hpp"
#include "Placeholders.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned MaxLevel = 150;
constexpr unsigned MaxExitSteps = 64;

constexpr unsigned MaxCopies = 12;
}

RegionBuilder::RegionBuilder(FunctionState &Function)
    : Function(Function), Program(Function.Program), Proto(Function.Proto), Instructions(Function.Proto.Instructions),
      Flow(Function.Flow), Translator(Function), Values(Function, Translator), Conditions(Function, Translator, Values),
      VisitCounts(Function.Proto.Instructions.size())
{
}

// Going through the code

StatementList RegionBuilder::Build()
{
    Loops = FindLoops(Function);
    return BuildRegion(0, unsigned(Proto.Code.size()), {}, 0);
}

StatementList RegionBuilder::BuildRegion(unsigned StartPc, unsigned EndPc, const LoopExits &Exits, unsigned Level,
                                         unsigned LoopStart)
{
    if (Level > MaxLevel)
        throw StructureError("control-flow nesting too deep");
    Region Current{StartPc, EndPc, Function.NodeAt(StartPc), Function.NodeAt(EndPc), Exits, Level, LoopStart, {}};
    if (Current.Node > Current.Limit)
        throw StructureError("region starts after its boundary: " + RegionText(Current));

    while (!Current.IsFinished && Current.Node != Current.Limit && Current.Node < Instructions.size())
    {
        Program.Budget.Spend();
        if (!Flow.IsReachable(Current.Node))
        {
            SkipUnreachable(Current);
            continue;
        }
        CountVisit(Current);
        BuildNext(Current);
    }
    return std::move(Current.Statements);
}

void RegionBuilder::SkipUnreachable(Region &Current) const
{
    while (Current.Node < Current.Limit && !Flow.IsReachable(Current.Node))
        ++Current.Node;
    if (Current.Node >= Current.Limit)
        return;

    const unsigned Start = Function.NodeAt(Current.StartPc);
    const auto &Sources = Flow.Predecessors[Current.Node];
    Current.IsFinished = std::none_of(Sources.begin(), Sources.end(),
                                      [&](unsigned Source) { return Source >= Start && Source < Current.Node; });
}

StatementList RegionBuilder::BuildInner(const Region &Outer, unsigned StartPc, unsigned EndPc)
{
    return BuildRegion(StartPc, EndPc, Outer.Exits, Outer.Level + 1);
}

void RegionBuilder::BuildNext(Region &Current)
{
    const auto &Instr = Instructions[Current.Node];
    if (Loops.WhileLoops[Current.Node] && Current.Node != Current.LoopStart)
        BuildWhileLoop(Current);
    else if (IsNextRound(Current))
    {
        Current.Statements.push_back(MakeStatement(StatementKind::Continue));
        Current.IsFinished = true;
    }
    else if (Instr.Op == Opcode::NumericForPrepare)
        BuildNumericLoop(Current);
    else if (IsGenericForPrepare(Instr.Op))
        BuildGenericLoop(Current);
    else if (IsConditionalJump(Instr.Op))
        BuildBranch(Current);
    else if (IsJump(Instr.Op) || (Instr.Op == Opcode::LoadBoolean && Instr.C) || Instr.Op == Opcode::ComparePrototype)
        BuildJump(Current);
    else
    {
        Translator.Translate(Instr, Current.Statements);
        Current.IsFinished = Instr.Op == Opcode::Return;
        ++Current.Node;
    }
}

void RegionBuilder::CountVisit(const Region &Current)
{
    if (++VisitCounts[Current.Node] > MaxCopies)
        throw StructureError("shared region exceeds duplication budget at " +
                             std::to_string(Instructions[Current.Node].Pc) + " in " + RegionText(Current));
}

std::string RegionBuilder::RegionText(const Region &Current) const
{
    return std::to_string(Current.StartPc) + ".." + std::to_string(Current.EndPc);
}

// Jumps and exits

RegionBuilder::ExitTarget RegionBuilder::MakeExit(int Pc) const
{
    return {Pc, int(FollowJumps(Function, unsigned(Pc)))};
}

bool RegionBuilder::IsLoopExit(const LoopExits &Exits, int Target) const
{
    if (Target < 0)
        return false;
    int Destination = int(FollowJumps(Function, unsigned(Target)));
    return Destination == Exits.Break.Destination || Destination == Exits.Continue.Destination ||
           Destination == Exits.NormalBreak.Destination;
}

bool RegionBuilder::AddExit(const Region &Current, int Target, StatementList &Out)
{
    auto IsAt = [&](const ExitTarget &Exit)
    {
        return Target == Exit.Pc || Target == Exit.Destination;
    };
    std::vector<unsigned> Passed;
    auto AddPassed = [&]
    {
        for (unsigned Node : Passed)
            Translator.Translate(Instructions[Node], Out);
    };

    for (unsigned Step = 0; Step < MaxExitSteps && Target >= 0; ++Step)
    {
        bool IsBreak = IsAt(Current.Exits.Break);
        bool IsNormalBreak = IsAt(Current.Exits.NormalBreak);
        if (IsBreak || IsNormalBreak || IsAt(Current.Exits.Continue))
        {
            AddPassed();
            if (IsBreak && !IsNormalBreak && Current.Exits.CompletedSymbol != None)
                Out.push_back(MakeAssignment(Current.Exits.CompletedSymbol, "false"));
            bool IsContinue = !IsBreak && !IsNormalBreak;
            Out.push_back(MakeStatement(IsContinue ? StatementKind::Continue : StatementKind::Break));
            return true;
        }
        if (unsigned(Target) >= Proto.Code.size())
            return false;

        unsigned Node = Function.NodeAt(unsigned(Target));
        const auto &Instr = Instructions[Node];
        const bool IsOutside = unsigned(Target) > Current.EndPc;
        Program.Budget.Spend();
        if (Instr.Op == Opcode::Return && IsOutside)
        {
            AddPassed();
            Translator.Translate(Instr, Out);
            return true;
        }

        bool HasNoEffect = Instr.Op == Opcode::CloseUpvalues || Instr.Op == Opcode::Nop || Instr.Op == Opcode::Coverage;
        if (IsJump(Instr.Op) && Instr.JumpTarget() != Target)
            Target = Instr.JumpTarget();
        else if (HasNoEffect || (IsOutside && Instr.JumpTarget() < 0))
        {
            Passed.push_back(Node);
            Target = int(Instr.NextPc);
        }
        else
            return false;
    }
    return false;
}

void RegionBuilder::BuildJump(Region &Current)
{
    const auto &Instr = Instructions[Current.Node];
    if (Instr.Op == Opcode::LoadBoolean)
        Translator.Translate(Instr, Current.Statements);

    int Target = SkipJumpIsland(Instr, Instr.JumpTarget());
    if (AddExit(Current, Target, Current.Statements))
    {
        Current.IsFinished = true;
        return;
    }
    std::string Jump = "jump at " + std::to_string(Instr.Pc) + " -> " + std::to_string(Target);
    if (Target < int(Instr.NextPc))
        throw StructureError(Jump + " crosses region " + RegionText(Current));
    if (unsigned(Target) > Current.EndPc)
        throw StructureError(Jump + " leaves region " + RegionText(Current));
    Current.Node = Function.NodeAt(unsigned(Target));
}

int RegionBuilder::SkipJumpIsland(const Instruction &Instr, int Target) const
{
    if (Target > int(Instr.Pc))
        return Target;
    unsigned Destination = FollowJumps(Function, unsigned(Target));
    return Destination > Instr.Pc ? int(Destination) : Target;
}

bool RegionBuilder::IsNextRound(const Region &Current) const
{
    const auto &Instr = Instructions[Current.Node];
    bool IsLoopTail = Instr.Op == Opcode::NumericForLoop || Instr.Op == Opcode::GenericForLoop;
    if (!IsLoopTail || Current.Exits.Continue.Pc < 0)
        return false;
    const auto &Tail = Instructions[Function.NodeAt(unsigned(Current.Exits.Continue.Pc))];
    return Tail.Op == Instr.Op && Tail.A == Instr.A && Tail.JumpTarget() == Instr.JumpTarget() &&
           (Instr.Op != Opcode::GenericForLoop || Tail.Aux == Instr.Aux) &&
           IsSameExit(Function, Tail.NextPc, Instr.NextPc);
}

// Loops

std::vector<unsigned> RegionBuilder::OuterVariablesOf(unsigned LoopPc) const
{
    auto Found = Function.OuterVariables.find(LoopPc);
    return Found == Function.OuterVariables.end() ? std::vector<unsigned>() : Found->second;
}

RegionBuilder::LoopEnd RegionBuilder::FindLoopEnd(Region &Current, const LoopNodes &Loop)
{
    LoopEnd End;
    End.FinishNode = Loop.Tail + 1;
    End.FinishPc = Function.PcOf(End.FinishNode);
    End.Node = FindLoopExit(Function, Loop);
    End.BreakPc = Function.PcOf(End.Node);
    if (End.Node == End.FinishNode)
        return End;

    if (End.Node <= Current.Limit)
        if (auto Defaults = FindMovableDefaults(Function, Loop, End.Node))
        {
            for (unsigned Node : *Defaults)
                Translator.Translate(Instructions[Node], Current.Statements);
            return End;
        }
    End.HasFinishCode = true;
    return End;
}

bool RegionBuilder::LeadsTo(unsigned FirstNode, unsigned EndNode, unsigned Target) const
{
    const auto &Sources = Flow.Predecessors[Target];
    return std::any_of(Sources.begin(), Sources.end(), [&](unsigned Source)
                       { return Source >= FirstNode && Source < EndNode && Flow.IsReachable(Source); });
}

void RegionBuilder::AddCompletedSymbol(Region &Current, LoopEnd &End)
{
    if (!End.HasFinishCode)
        return;
    End.CompletedSymbol = Program.AddSymbol("LoopCompleted", Function.Id, {.MustKeep = true});
    Current.Statements.push_back(MakeAssignment(End.CompletedSymbol, "true"));
}

void RegionBuilder::FinishLoop(Region &Current, Statement Loop, const LoopEnd &End, const char *LoopName)
{
    if (End.HasFinishCode && !MentionsSymbol(Loop, End.CompletedSymbol))
    {
        Current.Statements.back() = std::move(Loop);
        Current.Node = End.FinishNode;
        return;
    }
    Current.Statements.push_back(std::move(Loop));
    if (!End.HasFinishCode)
    {
        Current.IsFinished = End.Node > Current.Limit;
        if (Current.IsFinished && !AddExit(Current, int(End.BreakPc), Current.Statements))
            throw StructureError(std::string("nested ") + LoopName + " loop has an unsupported exit at " +
                                 std::to_string(End.BreakPc));
        Current.Node = End.Node;
        return;
    }

    std::string Completed = SymbolPlaceholder(End.CompletedSymbol);
    if (End.Node > Current.Limit)
    {
        Statement Escaped = MakeStatement(StatementKind::If, "not " + Completed);
        if (!AddExit(Current, int(End.BreakPc), Escaped.Body))
            throw StructureError(std::string("nested ") + LoopName + " loop has an unsupported exit at " +
                                 std::to_string(End.BreakPc));
        Current.Statements.push_back(std::move(Escaped));
        Current.Node = End.FinishNode;
        return;
    }
    Statement Finished = MakeStatement(StatementKind::If, Completed);
    Finished.Body = BuildInner(Current, End.FinishPc, End.BreakPc);
    Current.Statements.push_back(std::move(Finished));
    Current.Node = End.Node;
}

void RegionBuilder::BuildWhileLoop(Region &Current)
{
    const unsigned Head = Current.Node;
    const int HeadPc = int(Instructions[Head].Pc);
    const unsigned Finish = Loops.WhileLoops[Head];
    if (Finish > Current.Limit)
        throw StructureError("loop leaves its containing region");

    LoopEnd End = FindLoopEnd(Current, {Head, Finish - 1, false});
    End.HasFinishCode &= LeadsTo(Head, Finish, End.FinishNode);
    AddCompletedSymbol(Current, End);
    LoopExits Exits;
    Exits.Break = MakeExit(int(End.BreakPc));
    Exits.NormalBreak = MakeExit(int(End.FinishPc));
    Exits.Continue = MakeExit(HeadPc);
    Exits.CompletedSymbol = End.CompletedSymbol;

    Statement Loop = MakeStatement(StatementKind::While, "true");
    Loop.OuterVariables = OuterVariablesOf(unsigned(HeadPc));
    Loop.Body = BuildRegion(unsigned(HeadPc), End.FinishPc, Exits, Current.Level + 1, Head);
    if (Loop.Body.empty() || !EndsList(Loop.Body.back().Kind))
        Loop.Body.push_back(MakeStatement(StatementKind::Break));
    FinishLoop(Current, std::move(Loop), End, "natural");
}

void RegionBuilder::BuildNumericLoop(Region &Current)
{
    const unsigned Head = Current.Node;
    const auto &Prepare = Instructions[Head];
    const unsigned TailNode = FindLoopTail(Function, Prepare);
    if (TailNode >= Current.Limit)
        throw StructureError("numeric loop leaves region");
    CheckNumericLoop(Function, Head, TailNode);
    const auto &Tail = Instructions[TailNode];

    unsigned Counter = Program.AddSymbol("Index", Function.Id, {.MustKeep = true, .IsParameter = true});
    std::string CounterText = SymbolPlaceholder(Counter);
    LoopEnd End = FindLoopEnd(Current, {Head, TailNode, true});
    if (End.Node == End.FinishNode)
        End.BreakPc = unsigned(Prepare.JumpTarget());
    AddCompletedSymbol(Current, End);

    auto Read = [&](unsigned Offset)
    {
        return Function.ReadText(Prepare.A + Offset, Prepare.Pc);
    };
    Statement Loop = MakeStatement(StatementKind::For, CounterText + " = " + Join({Read(2), Read(0), Read(1)}));
    Loop.Targets = {Counter};
    Loop.OuterVariables = OuterVariablesOf(Prepare.NextPc);
    Loop.Body = BuildRegion(Prepare.NextPc, Tail.Pc, ForLoopExits(End, Tail), Current.Level + 1);
    Loop.Body.insert(Loop.Body.begin(), Function.AssignRegister(Prepare.A + 2, Prepare.NextPc, CounterText, true));
    FinishLoop(Current, std::move(Loop), End, "numeric");
}

RegionBuilder::LoopExits RegionBuilder::ForLoopExits(const LoopEnd &End, const Instruction &Tail) const
{
    LoopExits Exits;
    Exits.Break = MakeExit(int(End.BreakPc));
    Exits.Continue = MakeExit(int(Tail.Pc));
    if (End.HasFinishCode)
        Exits.NormalBreak = MakeExit(int(End.FinishPc));
    Exits.CompletedSymbol = End.CompletedSymbol;
    return Exits;
}

void RegionBuilder::BuildGenericLoop(Region &Current)
{
    const unsigned Head = Current.Node;
    const auto &Prepare = Instructions[Head];
    const unsigned TailNode = FindLoopTail(Function, Prepare);
    const std::string Place = "generic loop at " + std::to_string(Prepare.Pc);
    if (TailNode >= Current.Limit)
    {
        std::string TailText = TailNode < Instructions.size() ? std::to_string(Instructions[TailNode].Pc) : "missing";
        throw StructureError(Place + " tail " + TailText + " leaves region " + RegionText(Current));
    }
    if (std::string Problem = FindGenericLoopProblem(Function, Head, TailNode, true); !Problem.empty())
        throw StructureError(Place + ": " + Problem);
    const auto &Tail = Instructions[TailNode];
    LoopEnd End = FindLoopEnd(Current, {Head, TailNode, true});

    Statement Loop = MakeStatement(StatementKind::For);
    Loop.OuterVariables = OuterVariablesOf(Prepare.NextPc);
    std::vector<std::string> Variables;
    StatementList Copies;
    for (unsigned Index = 0; Index < LoopVariableCount(Tail); ++Index)
    {
        unsigned Register = Prepare.A + 3 + Index;
        unsigned Known = Function.WrittenSymbol(Register, Prepare.NextPc);
        bool IsUsed = std::find(Loop.Targets.begin(), Loop.Targets.end(), Known) != Loop.Targets.end();
        if (Program.Symbols[Known].IsDebugName && Function.IsStable(Known) && Known != Function.Registers[Register] &&
            !IsUsed)
        {
            Program.Symbols[Known].IsParameter = true;
            Program.Symbols[Known].MustKeep = true;
            Loop.Targets.push_back(Known);
        }
        else
        {
            Loop.Targets.push_back(
                Program.AddSymbol(LoopVariableName(Index), Function.Id, {.MustKeep = true, .IsParameter = true}));
            Copies.push_back(
                Function.AssignRegister(Register, Prepare.NextPc, SymbolPlaceholder(Loop.Targets.back()), true));
        }
        Variables.push_back(SymbolPlaceholder(Loop.Targets.back()));
    }
    AddCompletedSymbol(Current, End);

    auto Read = [&](unsigned Offset)
    {
        return Function.ReadText(Prepare.A + Offset, Prepare.Pc);
    };
    Loop.Text = Join(Variables) + " in " + Join({Read(0), Read(1), Read(2)});
    Loop.Body = BuildRegion(Prepare.NextPc, Tail.Pc, ForLoopExits(End, Tail), Current.Level + 1);
    Loop.Body.insert(Loop.Body.begin(), Copies.begin(), Copies.end());
    FinishLoop(Current, std::move(Loop), End, "generic");
}

// Branches

void RegionBuilder::BuildBranch(Region &Current)
{
    if (Values.Build(Current.Node, Current.Limit, Current.Statements))
        return;

    const auto &Instr = Instructions[Current.Node];
    BranchTest Test = Conditions.Build(Current.Node, Current.Limit);
    Test.Target = SkipJumpIsland(Instr, Test.Target);
    if (auto Others = Conditions.FindSeparatedTests(Test, Current.Limit); NeedsFlag(Current, Test, Others))
    {
        auto Variable = FindTestedVariable(Test, Others);
        Test = Variable ? BuildWithVariable(Current, Test, Others, *Variable) : BuildFlag(Current, Test, Others);
    }

    Statement Branch = MakeStatement(StatementKind::If, Test.Text);
    if (AddExit(Current, Test.Target, Branch.Body))
    {
        Current.Statements.push_back(std::move(Branch));
        Current.Node = Test.LastNode + 1;
        return;
    }
    if (Test.Target <= int(Instr.Pc))
        throw StructureError("conditional at " + std::to_string(Instr.Pc) + " -> " + std::to_string(Test.Target) +
                             " crosses region " + RegionText(Current) + " (break " +
                             std::to_string(Current.Exits.Break.Pc) + ", continue " +
                             std::to_string(Current.Exits.Continue.Pc) + ")");

    unsigned JoinPc = FindJoin(Current, Test);
    Branch.Text = "not (" + Test.Text + ")";
    Branch.Body = BuildInner(Current, Test.Fallthrough, JoinPc);
    if (JoinPc != unsigned(Test.Target))
        Branch.ElseBody = BuildInner(Current, unsigned(Test.Target), JoinPc);
    Current.Statements.push_back(std::move(Branch));
    Current.Node = Function.NodeAt(JoinPc);
}

// Tests with statements between them

bool RegionBuilder::NeedsFlag(const Region &Current, const BranchTest &Test,
                              const std::vector<SeparatedTest> &Others) const
{
    auto LeavesRegion = [&](int Target)
    {
        return IsLoopExit(Current.Exits, Target) ||
               Instructions[Function.NodeAt(unsigned(Target))].Op == Opcode::Return;
    };
    if (Others.empty() || LeavesRegion(Test.Target))
        return false;
    if (Others.back().IsInverted)
        return !LeavesRegion(Instructions[Others.back().TestNode].JumpTarget());
    BranchTest All = Test;
    All.LastNode = Others.back().TestNode;
    All.Fallthrough = Instructions[All.LastNode].NextPc;
    return FindJoin(Current, All) != unsigned(Test.Target);
}

std::optional<unsigned> RegionBuilder::FindTestedVariable(const BranchTest &First,
                                                          const std::vector<SeparatedTest> &Others) const
{
    const auto &Last = Instructions[Others.back().TestNode];
    if (Last.Op != Opcode::JumpIf || !Others.back().IsInverted)
        return std::nullopt;
    auto IsNeeded = [&](unsigned Node)
    {
        return Flow.LiveIn[Node].test(Last.A);
    };
    const bool IsOldValueNeeded = std::any_of(Others.begin(), Others.end(),
                                              [&](const SeparatedTest &Other) { return IsNeeded(Other.FirstNode); });
    if (IsOldValueNeeded || IsNeeded(Function.NodeAt(unsigned(First.Target))))
        return std::nullopt;
    const unsigned Variable = Function.ReadSymbol(Last.A, Last.Pc);
    return Program.Symbols[Variable].IsBoxed ? std::nullopt : std::optional(Variable);
}

BranchTest RegionBuilder::BuildWithVariable(Region &Current, const BranchTest &First,
                                            const std::vector<SeparatedTest> &Others, unsigned Variable)
{
    const std::string VariableText = SymbolPlaceholder(Variable);
    Current.Statements.push_back(MakeAssignment(Variable, SimplifyCondition(NegateCondition(First.Text))));
    for (const auto &Other : Others)
    {
        Statement Guard = MakeStatement(StatementKind::If, VariableText);
        Guard.Body = BuildInner(Current, Instructions[Other.FirstNode].Pc, Instructions[Other.TestNode].Pc);
        if (!Other.IsInverted)
        {
            const std::string Text = Translator.ConditionText(Instructions[Other.TestNode]);
            Guard.Body.push_back(MakeAssignment(Variable, SimplifyCondition(NegateCondition(Text))));
        }
        Current.Statements.push_back(std::move(Guard));
    }
    const auto &Last = Others.back();
    return {VariableText, Instructions[Last.TestNode].JumpTarget(), unsigned(First.Target), Last.TestNode};
}

BranchTest RegionBuilder::BuildFlag(Region &Current, const BranchTest &First, const std::vector<SeparatedTest> &Others)
{
    const unsigned Flag = Program.AddSymbol("Condition", Function.Id);
    const std::string FlagText = SymbolPlaceholder(Flag);
    Current.Statements.push_back(MakeAssignment(Flag, SimplifyCondition(First.Text)));
    for (const auto &Other : Others)
    {
        Statement Guard = MakeStatement(StatementKind::If, "not " + FlagText);
        Guard.Body = BuildInner(Current, Instructions[Other.FirstNode].Pc, Instructions[Other.TestNode].Pc);
        std::string Text = Translator.ConditionText(Instructions[Other.TestNode]);
        Guard.Body.push_back(MakeAssignment(Flag, SimplifyCondition(Other.IsInverted ? NegateCondition(Text) : Text)));
        Current.Statements.push_back(std::move(Guard));
    }
    const auto &Last = Others.back();
    if (Last.IsInverted)
        return {"not " + FlagText, Instructions[Last.TestNode].JumpTarget(), unsigned(First.Target), Last.TestNode};
    return {FlagText, First.Target, Instructions[Last.TestNode].NextPc, Last.TestNode};
}

// Where branches meet again

unsigned RegionBuilder::FindJoin(const Region &Current, const BranchTest &Test) const
{
    auto JumpsPast = [&](const Instruction &Instr, unsigned Pc)
    {
        if (Instr.JumpTarget() <= int(Pc) || IsLoopExit(Current.Exits, Instr.JumpTarget()))
            return false;
        return Instructions[Function.NodeAt(unsigned(Instr.JumpTarget()))].Op != Opcode::Return;
    };

    const auto Target = unsigned(Test.Target);
    unsigned JoinPc = Target;
    for (unsigned Node = Test.LastNode + 1; Node < Function.NodeAt(std::min(JoinPc, Current.EndPc)); ++Node)
        if (JumpsPast(Instructions[Node], Target))
            JoinPc = std::max(JoinPc, unsigned(Instructions[Node].JumpTarget()));

    int Post = Flow.PostDominators[Current.Node];
    if (Post >= 0 && unsigned(Post) < Instructions.size())
    {
        unsigned PostPc = Instructions[unsigned(Post)].Pc;
        bool IsSkipped = PostPc >= JoinPc || PostPc < std::max(Target, Test.Fallthrough);
        for (unsigned Node = Test.LastNode + 1; !IsSkipped && Node < std::min(unsigned(Post), Current.Limit); ++Node)
        {
            Program.Budget.Spend();
            IsSkipped = JumpsPast(Instructions[Node], PostPc);
        }
        if (!IsSkipped)
            JoinPc = PostPc;
    }

    JoinPc = ExtendPastLoops(Current, Test.LastNode + 1, std::min(JoinPc, Current.EndPc));
    unsigned StartPc = Instructions[Current.Node].Pc;
    if (JoinPc <= StartPc)
        throw StructureError("branch rejoins a loop header at " + std::to_string(StartPc) + " -> " +
                             std::to_string(JoinPc) + " in " + RegionText(Current));
    return JoinPc;
}

unsigned RegionBuilder::ExtendPastLoops(const Region &Current, unsigned FirstNode, unsigned JoinPc) const
{
    unsigned Join = Function.NodeAt(JoinPc);
    for (unsigned Node = FirstNode; Node < Join; ++Node)
    {
        if (Loops.AllLoops[Node] <= Join)
            continue;
        Join = Loops.AllLoops[Node];
        if (Join > Current.Limit)
            throw StructureError("branch cuts a containing loop");
    }
    return Function.PcOf(Join);
}
}
