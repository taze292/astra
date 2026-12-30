#include "GraphBuilder.hpp"

#include "CaptureCheck.hpp"
#include "ExpressionText.hpp"
#include "GraphLoops.hpp"
#include "JumpFlags.hpp"
#include "LoopEntries.hpp"
#include "Placeholders.hpp"

#include <algorithm>
#include <iterator>

namespace Astra
{
namespace
{
constexpr unsigned MaxLevel = 150;
constexpr std::size_t MaxCopiedLength = 60;

void Append(StatementList &List, StatementList Added)
{
    List.insert(List.end(), std::make_move_iterator(Added.begin()), std::make_move_iterator(Added.end()));
}

bool IsFinished(const StatementList &List)
{
    return !List.empty() && EndsList(List.back().Kind);
}

class GraphBuilder
{
public:
    GraphBuilder(FunctionState &Function, JumpGraph &Graph)
        : Function(Function), Graph(Graph), Loops(Graph, Function.Program.Budget), Flags(Function),
          IsReached(Graph.Blocks.size())
    {
    }

    bool IsSafe(const StatementList &Statements) const
    {
        return !HasUnknownCaptures && HasSafeCaptures(Function, Statements);
    }

    bool HasKnownRounds() const
    {
        std::set<unsigned> Starts;
        for (const auto &Loop : Loops.Loops)
        {
            const auto &Nodes = Graph.Blocks[Loop.Header].FirstNodes;
            const unsigned StartPc = Function.PcOf(Nodes.front());
            if (!Starts.insert(StartPc).second && Function.OuterVariables.contains(StartPc))
                return false;
            const auto &Sources = Loops.Sources[Loop.Header];
            const bool HasForwardRound =
                std::ranges::any_of(Sources,
                                    [&](unsigned Source)
                                    {
                                        return Loops.IsBackward(Source, Loop.Header) &&
                                               Graph.Blocks[Source].FirstNodes.front() < Nodes.front();
                                    });
            if (Nodes.size() > 1 || HasForwardRound)
                return false;
        }
        return std::ranges::all_of(Function.OuterVariables,
                                   [&](const auto &Outer) { return Starts.contains(Outer.first); });
    }

    StatementList Build()
    {
        StatementList Result = BuildList(0, false);
        Flags.AddFirstValues(Result);
        return Result;
    }

private:
    // What runs after the current code

    struct Follower
    {
        unsigned Block;
        std::vector<unsigned> SkipFlags;
    };

    struct Scope
    {
        unsigned Loop = None;
        std::vector<Follower> Followers;
        std::size_t NextFollower = 0;
        std::vector<unsigned> LeavingJumps;
    };

    struct JumpPlan
    {
        StatementKind Leave = StatementKind::Block;
        bool NeedsFlag = false;
        bool IsContinue = false;
        std::vector<Follower *> Skipped;
        Scope *LeftLoop = nullptr;
    };

    FunctionState &Function;
    JumpGraph &Graph;
    GraphLoops Loops;
    JumpFlags Flags;
    std::vector<Scope> Scopes;
    std::vector<bool> IsReached;
    unsigned Level = 0;
    bool HasUnknownCaptures = false;

    // Writing one list of statements

    StatementList BuildList(unsigned Block, bool IsLoopBody)
    {
        if (++Level > MaxLevel)
            throw StructureError("control-flow nesting too deep");
        const std::size_t FirstScope = Scopes.size();
        StatementList Out;
        while (true)
        {
            Function.Program.Budget.Spend();
            if (Block != None)
            {
                if (IsFinished(Out))
                    throw StructureError("code after the end of a block");
                const unsigned Loop = IsLoopBody ? None : Loops.HeaderOf[Block];
                Block = Loop == None ? BuildBlock(Block, Out) : BuildWhileLoop(Loop, Out);
                IsLoopBody = false;
                continue;
            }
            if (Scopes.size() == FirstScope)
                break;
            Block = TakeFollower(Out);
        }
        --Level;
        return Out;
    }

    unsigned TakeFollower(StatementList &Out)
    {
        auto &Current = Scopes.back();
        if (Current.NextFollower == Current.Followers.size())
        {
            Scopes.pop_back();
            return None;
        }
        const Follower Next = std::move(Current.Followers[Current.NextFollower++]);
        if (Current.NextFollower == Current.Followers.size())
            Scopes.pop_back();
        if (!IsReached[Next.Block])
            return None;
        if (Next.SkipFlags.empty())
            return Next.Block;
        Statement Guard = MakeStatement(StatementKind::If, Flags.NoneSet(Next.SkipFlags));
        Guard.Body = BuildList(Next.Block, false);
        Out.push_back(std::move(Guard));
        return None;
    }

    unsigned BuildBlock(unsigned Index, StatementList &Out)
    {
        AddFollowers(Index);
        auto &Block = Graph.Blocks[Index];
        Append(Out, std::move(Block.Statements));
        switch (Block.End)
        {
        case BlockEnd::Return:
            return None;
        case BlockEnd::Jump:
            return GoTo(Index, Block.Next, Out);
        case BlockEnd::ForLoop:
            return BuildForLoop(Index, Out);
        default:
            return BuildBranch(Index, Out);
        }
    }

    void AddFollowers(unsigned Index)
    {
        Scope Added;
        for (unsigned Child : Loops.Children[Index])
            if (!Loops.HasOneSource(Child) && !Loops.IsAfterLoop(Child))
                Added.Followers.push_back({Child, {}});
        if (Added.Followers.empty())
            return;
        std::ranges::sort(Added.Followers, {}, [&](const Follower &Next) { return Loops.Order[Next.Block]; });
        Scopes.push_back(std::move(Added));
    }

    // Jumps

    unsigned GoTo(unsigned From, unsigned To, StatementList &Out)
    {
        if (IsInline(From, To))
            return To;
        Jump(To, Out);
        return None;
    }

    bool IsInline(unsigned From, unsigned To) const
    {
        return Loops.HasOneSource(To) && !Loops.IsAfterLoop(To) && !Loops.IsBackward(From, To);
    }

    JumpPlan PlanJump(unsigned To)
    {
        JumpPlan Plan;
        for (std::size_t Index = Scopes.size(); Index-- > 0;)
        {
            auto &Current = Scopes[Index];
            if (Current.Loop == None)
            {
                for (std::size_t Next = Current.NextFollower; Next < Current.Followers.size(); ++Next)
                {
                    if (Current.Followers[Next].Block == To)
                    {
                        Plan.NeedsFlag |= !Plan.Skipped.empty();
                        return Plan;
                    }
                    Plan.Skipped.push_back(&Current.Followers[Next]);
                }
                continue;
            }

            const auto &Loop = Loops.Loops[Current.Loop];
            const bool IsNextRound = Loop.Header == To;
            if (IsNextRound && Plan.Skipped.empty())
                return Plan;
            Plan.Skipped.clear();
            Plan.Leave = IsNextRound ? StatementKind::Continue : StatementKind::Break;
            if (IsNextRound || Loop.Next == To)
                return Plan;
            Plan.NeedsFlag = true;
            Plan.IsContinue = IsHeaderOfScope(To);
            Plan.LeftLoop = &Current;
            return Plan;
        }
        throw StructureError("a jump leads nowhere");
    }

    bool IsHeaderOfScope(unsigned Block) const
    {
        return std::ranges::any_of(Scopes, [&](const Scope &Current)
                                   { return Current.Loop != None && Loops.Loops[Current.Loop].Header == Block; });
    }

    void Jump(unsigned To, StatementList &Out)
    {
        JumpPlan Plan = PlanJump(To);
        if (Plan.NeedsFlag && CanCopy(To))
        {
            Append(Out, Graph.Blocks[To].Statements);
            return;
        }
        if (Plan.NeedsFlag || Plan.Leave == StatementKind::Block)
            IsReached[To] = true;
        if (Plan.NeedsFlag)
        {
            const unsigned Flag = Flags.Get(To, Plan.IsContinue);
            Out.push_back(MakeAssignment(Flag, "true"));
            UsePlan(Plan, To, Flag);
        }
        if (Plan.Leave != StatementKind::Block)
            Out.push_back(MakeStatement(Plan.Leave));
    }

    static void UsePlan(const JumpPlan &Plan, unsigned To, unsigned Flag)
    {
        auto AddOnce = [](std::vector<unsigned> &List, unsigned Item)
        {
            if (std::ranges::find(List, Item) == List.end())
                List.push_back(Item);
        };
        for (Follower *Skipped : Plan.Skipped)
            AddOnce(Skipped->SkipFlags, Flag);
        if (Plan.LeftLoop)
            AddOnce(Plan.LeftLoop->LeavingJumps, To);
    }

    bool CanCopy(unsigned Index) const
    {
        const auto &Block = Graph.Blocks[Index];
        return Block.End == BlockEnd::Return && Block.Statements.size() == 1 &&
               Block.Statements[0].Text.size() <= MaxCopiedLength;
    }

    // Branches

    StatementList BuildSide(unsigned From, unsigned To)
    {
        if (IsInline(From, To))
            return BuildList(To, false);
        StatementList Out;
        Jump(To, Out);
        return Out;
    }

    unsigned BuildBranch(unsigned Index, StatementList &Out)
    {
        const auto &Block = Graph.Blocks[Index];
        const std::string WhenTrue = Block.Condition;
        const std::string WhenFalse = "not (" + Block.Condition + ")";
        auto Size = [&](unsigned To)
        {
            return IsInline(Index, To) ? Loops.CountDominated(To) : 0;
        };
        auto AddIf = [&](const std::string &Condition, StatementList Body, StatementList ElseBody = {})
        {
            Statement Branch = MakeStatement(StatementKind::If, Condition);
            Branch.Body = std::move(Body);
            Branch.ElseBody = std::move(ElseBody);
            Out.push_back(std::move(Branch));
        };

        const bool IsTargetFirst = Size(Block.Target) <= Size(Block.Next);
        const unsigned FirstTo = IsTargetFirst ? Block.Target : Block.Next;
        const unsigned SecondTo = IsTargetFirst ? Block.Next : Block.Target;
        const auto &FirstCondition = IsTargetFirst ? WhenTrue : WhenFalse;
        const auto &SecondCondition = IsTargetFirst ? WhenFalse : WhenTrue;

        StatementList First = BuildSide(Index, FirstTo);
        if (IsFinished(First))
        {
            AddIf(FirstCondition, std::move(First));
            return GoTo(Index, SecondTo, Out);
        }
        StatementList Second = BuildSide(Index, SecondTo);
        if (IsFinished(Second))
        {
            AddIf(SecondCondition, std::move(Second));
            Append(Out, std::move(First));
        }
        else if (First.empty())
            AddIf(SecondCondition, std::move(Second));
        else if (Second.empty())
            AddIf(FirstCondition, std::move(First));
        else if (IsTargetFirst)
            AddIf(WhenFalse, std::move(Second), std::move(First));
        else
            AddIf(WhenFalse, std::move(First), std::move(Second));
        return None;
    }

    // Loops

    unsigned BuildWhileLoop(unsigned Id, StatementList &Out)
    {
        const auto &Loop = Loops.Loops[Id];
        if (!Loop.After.empty())
        {
            Scope After;
            for (unsigned Next : Loop.After)
                After.Followers.push_back({Next, {}});
            Scopes.push_back(std::move(After));
        }
        return BuildLoop(Id, MakeStatement(StatementKind::While, "true"), Loop.Header, Out);
    }

    unsigned BuildForLoop(unsigned Index, StatementList &Out)
    {
        auto &Block = Graph.Blocks[Index];
        return BuildLoop(Loops.HeaderOf[Block.Target], std::move(Block.Loop), Index, Out);
    }

    unsigned BuildLoop(unsigned Id, Statement Loop, unsigned From, StatementList &Out)
    {
        const unsigned Header = Loops.Loops[Id].Header;
        AddOuterVariables(Loop, Header);
        Scope Inside;
        Inside.Loop = Id;
        Scopes.push_back(std::move(Inside));
        Append(Loop.Body, BuildList(Header, true));
        const auto LeavingJumps = std::move(Scopes.back().LeavingJumps);
        Scopes.pop_back();
        Out.push_back(std::move(Loop));

        std::vector<unsigned> SkipFlags;
        for (unsigned To : LeavingJumps)
        {
            const JumpPlan Plan = PlanJump(To);
            const unsigned Flag = Flags.Get(To, IsHeaderOfScope(To));
            UsePlan(Plan, To, Flag);
            if (Plan.Leave == StatementKind::Block)
            {
                SkipFlags.push_back(Flag);
                continue;
            }
            Statement Leave = MakeStatement(StatementKind::If, Flags.AnySet({Flag}));
            Leave.Body.push_back(MakeStatement(Plan.Leave));
            Out.push_back(std::move(Leave));
        }

        const unsigned Next = Loops.Loops[Id].Next;
        if (Next == None)
            return None;
        if (SkipFlags.empty())
            return GoTo(From, Next, Out);
        StatementList After = BuildSide(From, Next);
        if (After.empty())
            return None;
        Statement Guard = MakeStatement(StatementKind::If, Flags.NoneSet(SkipFlags));
        Guard.Body = std::move(After);
        Out.push_back(std::move(Guard));
        return None;
    }

    // Variables that keep their value between rounds

    void AddOuterVariables(Statement &Loop, unsigned Header)
    {
        std::set<unsigned> Found(Loop.OuterVariables.begin(), Loop.OuterVariables.end());
        const auto &Proto = Function.Proto;
        const auto &Nodes = Graph.Blocks[Header].FirstNodes;
        const bool HasManyEntries = Nodes.size() > 1;
        for (unsigned Node : Nodes)
        {
            const auto Captured = Function.OuterVariablesOf(Function.PcOf(Node));
            Found.insert(Captured.begin(), Captured.end());
            for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
            {
                const bool HasNoValue = Register >= Proto.ParameterCount && Function.Flow.LiveIn[0].test(Register);
                if (!Function.Flow.LiveIn[Node].test(Register) || !(HasManyEntries || HasNoValue))
                    continue;
                const unsigned SymbolId = Function.ReadSymbol(Register, Function.PcOf(Node));
                const auto &Variable = Function.Program.Symbols[SymbolId];
                HasUnknownCaptures |= !Variable.IsBoxed && (Variable.IsShared || Variable.IsCaptured);
                Found.insert(SymbolId);
            }
        }
        Loop.OuterVariables.assign(Found.begin(), Found.end());
    }
};

StatementList BuildSafely(FunctionState &Function)
{
    Function.StartAgain();
    JumpGraph Graph = ReadJumpGraph(Function);
    GiveLoopsOneEntry(Function, Graph);
    GraphBuilder Builder(Function, Graph);
    if (!Function.UsesSafeCaptures && !Function.OuterVariables.empty() && !Builder.HasKnownRounds())
    {
        Function.UseSafeCaptures();
        return BuildSafely(Function);
    }
    StatementList Result = Builder.Build();
    if (Function.UsesSafeCaptures || Builder.IsSafe(Result))
        return Result;
    Function.UseSafeCaptures();
    return BuildSafely(Function);
}
}

StatementList BuildFromGraph(FunctionState &Function)
{
    return BuildSafely(Function);
}
}
