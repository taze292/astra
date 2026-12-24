#include "BranchCleanup.hpp"

#include "ExpressionSimplifier.hpp"
#include "ExpressionText.hpp"
#include "Placeholders.hpp"

#include <algorithm>
#include <iterator>

namespace Astra
{
namespace
{
constexpr std::size_t MaxChoiceLength = 110;

void InsertAt(StatementList &List, std::size_t Index, StatementList Added)
{
    List.insert(List.begin() + std::ptrdiff_t(Index), std::make_move_iterator(Added.begin()),
                std::make_move_iterator(Added.end()));
}

void RemoveFrom(StatementList &List, std::size_t Index, std::size_t Count = 1)
{
    auto First = List.begin() + std::ptrdiff_t(Index);
    List.erase(First, First + std::ptrdiff_t(Count));
}

bool ContainsNewline(const std::string &Text)
{
    return Text.find('\n') != std::string::npos;
}

class BranchCleaner
{
public:
    explicit BranchCleaner(const ProgramState &Program) : Program(Program) {}

    bool HasChanged = false;

    void CleanList(StatementList &List)
    {
        for (auto &Current : List)
        {
            CleanList(Current.Body);
            CleanList(Current.ElseBody);
            if (IsLoop(Current.Kind))
                CleanLoop(Current);
            if (Current.Kind == StatementKind::If)
                CleanIf(Current);
        }
        for (std::size_t Index = 0; Index < List.size(); ++Index)
            MoveCommonEnd(List, Index);
        for (std::size_t Index = 0; Index < List.size(); ++Index)
            Index += MoveCommonStart(List, Index);
        for (std::size_t Index = 0; Index < List.size(); ++Index)
        {
            if (MergeIntoPrevious(List, Index))
                --Index;
            else
                TurnIntoChoice(List[Index]);
        }
    }

private:
    const ProgramState &Program;

    // Loops and ifs

    void CleanLoop(Statement &Loop)
    {
        if (!Loop.Body.empty() && Loop.Body.back().Kind == StatementKind::Continue)
        {
            Loop.Body.pop_back();
            HasChanged = true;
        }
        if (Loop.Kind != StatementKind::While || Loop.Text != "true" || Loop.Body.empty())
            return;

        const auto &First = Loop.Body.front();
        bool IsLoopTest = First.Kind == StatementKind::If && First.ElseBody.empty() && First.Body.size() == 1 &&
                          First.Body[0].Kind == StatementKind::Break;
        if (IsLoopTest)
        {
            Loop.Text = CleanCondition(NegateCondition(First.Text));
            RemoveFrom(Loop.Body, 0);
            HasChanged = true;
        }
    }

    void CleanIf(Statement &Branch)
    {
        std::string Condition = CleanCondition(Branch.Text);
        HasChanged |= Condition != Branch.Text;
        Branch.Text = std::move(Condition);
        if (Branch.Body.empty() && !Branch.ElseBody.empty())
            SwapArms(Branch);

        if (IsOnlyIf(Branch.Body) && IsSameList(Branch.ElseBody, Branch.Body[0].ElseBody))
        {
            Statement Inner = std::move(Branch.Body[0]);
            Branch.Text = "(" + Branch.Text + ") and (" + Inner.Text + ")";
            Branch.Body = std::move(Inner.Body);
            HasChanged = true;
        }

        if (IsOnlyIf(Branch.Body) && !Branch.ElseBody.empty())
            SwapArms(Branch);

        if (IsOnlyIf(Branch.ElseBody) && IsSameList(Branch.Body, Branch.ElseBody[0].Body))
        {
            Statement Inner = std::move(Branch.ElseBody[0]);
            Branch.Text = "(" + Branch.Text + ") or (" + Inner.Text + ")";
            Branch.ElseBody = std::move(Inner.ElseBody);
            HasChanged = true;
        }
    }

    static bool IsOnlyIf(const StatementList &List)
    {
        return List.size() == 1 && List[0].Kind == StatementKind::If;
    }

    void SwapArms(Statement &Branch)
    {
        Branch.Text = CleanCondition(NegateCondition(Branch.Text));
        Branch.Body.swap(Branch.ElseBody);
        HasChanged = true;
    }

    // Code that both branches share

    void MoveCommonEnd(StatementList &List, std::size_t Index)
    {
        auto &Branch = List[Index];
        if (Branch.Kind != StatementKind::If || HasSameValues(Branch))
            return;
        StatementList Common;
        while (!Branch.Body.empty() && !Branch.ElseBody.empty() &&
               IsSameStatement(Branch.Body.back(), Branch.ElseBody.back()))
        {
            Common.push_back(std::move(Branch.Body.back()));
            Branch.Body.pop_back();
            Branch.ElseBody.pop_back();
        }
        if (Common.empty())
            return;
        std::reverse(Common.begin(), Common.end());
        InsertAt(List, Index + 1, std::move(Common));
        HasChanged = true;
    }

    std::size_t MoveCommonStart(StatementList &List, std::size_t Index)
    {
        auto &Branch = List[Index];
        if (Branch.Kind != StatementKind::If || HasSameValues(Branch))
            return 0;
        std::size_t Count = 0;
        while (Count < Branch.Body.size() && Count < Branch.ElseBody.size() &&
               IsSameStatement(Branch.Body[Count], Branch.ElseBody[Count]) &&
               CanMoveBefore(Branch.Body[Count], Branch.Text))
            ++Count;
        if (Count == 0)
            return 0;

        auto First = Branch.Body.begin();
        StatementList Common(std::make_move_iterator(First), std::make_move_iterator(First + std::ptrdiff_t(Count)));
        RemoveFrom(Branch.Body, 0, Count);
        RemoveFrom(Branch.ElseBody, 0, Count);
        InsertAt(List, Index, std::move(Common));
        HasChanged = true;
        return Count;
    }

    bool CanMoveBefore(const Statement &Current, const std::string &Condition) const
    {
        if (Current.Kind != StatementKind::Assign || Current.Targets.size() != 1 || !Current.OuterVariables.empty() ||
            Current.IsTableConstructor)
            return false;
        unsigned Target = Current.Targets[0];
        if (!IsStable(Target) || Condition.find(SymbolPlaceholder(Target)) != std::string::npos)
            return false;
        auto Source = AsSymbol(Current.Text);
        return IsLiteral(Current.Text) || (Source && IsStable(*Source));
    }

    bool IsStable(unsigned SymbolId) const
    {
        return !Program.Symbols[SymbolId].IsBoxed && !Program.Symbols[SymbolId].IsShared;
    }

    static bool IsSingleAssignment(const StatementList &List)
    {
        return List.size() == 1 && List[0].Kind == StatementKind::Assign && List[0].Targets.size() == 1;
    }

    static bool HasSameValues(const Statement &Branch)
    {
        return IsSingleAssignment(Branch.Body) && IsSameList(Branch.Body, Branch.ElseBody) && Branch.Body[0].IsPure;
    }

    // Turning branches into values

    bool MergeIntoPrevious(StatementList &List, std::size_t Index)
    {
        const auto &Branch = List[Index];
        if (Index == 0 || Branch.Kind != StatementKind::If || !IsSingleAssignment(Branch.Body) ||
            !Branch.ElseBody.empty())
            return false;
        const auto &Value = Branch.Body[0];
        auto &Previous = List[Index - 1];
        const std::string Variable = SymbolPlaceholder(Value.Targets[0]);
        if (Previous.Kind != StatementKind::Assign || Previous.Targets != Value.Targets ||
            Value.Text.find(Variable) != std::string::npos)
            return false;

        std::string Condition = CleanCondition(Branch.Text);
        if (Condition != Variable && Condition != "not " + Variable)
            return false;
        const char *Operator = Condition == Variable ? " and " : " or ";
        Previous.Text = "((" + RemoveOuterParentheses(Previous.Text) + ")" + Operator + "(" +
                        RemoveOuterParentheses(Value.Text) + "))";
        Previous.IsPure = false;
        Previous.IsCall = false;
        RemoveFrom(List, Index);
        HasChanged = true;
        return true;
    }

    void TurnIntoChoice(Statement &Branch)
    {
        if (Branch.Kind != StatementKind::If || !IsSingleAssignment(Branch.Body) ||
            !IsSingleAssignment(Branch.ElseBody) || Branch.Body[0].Targets != Branch.ElseBody[0].Targets)
            return;
        const std::string Condition = CleanCondition(Branch.Text);
        const auto &First = Branch.Body[0].Text;
        const auto &Second = Branch.ElseBody[0].Text;
        if (ContainsNewline(First) || ContainsNewline(Second) || ContainsNewline(Condition) ||
            Condition.size() + First.size() + Second.size() > MaxChoiceLength)
            return;

        Statement Result = Branch.Body[0];
        Result.Text = BranchValue(Condition, RemoveOuterParentheses(First), RemoveOuterParentheses(Second));
        Result.IsPure = false;
        Result.IsCall = false;
        Branch = std::move(Result);
        HasChanged = true;
    }

    static std::string BranchValue(const std::string &Condition, const std::string &WhenTrue,
                                   const std::string &WhenFalse)
    {
        if (WhenTrue == "true" && IsBooleanExpression(Condition))
            return "((" + Condition + ") or (" + WhenFalse + "))";
        bool IsTruthy = IsLiteral(WhenTrue) && WhenTrue != "nil" && WhenTrue != "false" && WhenTrue != "{}";
        if (IsTruthy && SplitAtOperator(WhenFalse, " or ").size() == 1)
            return "((" + Condition + ") and (" + WhenTrue + ") or (" + WhenFalse + "))";
        return "(" + ChoiceText(Condition, WhenTrue, WhenFalse) + ")";
    }
};
}

bool CleanUpBranches(const ProgramState &Program, StatementList &Statements)
{
    BranchCleaner Cleaner(Program);
    Cleaner.CleanList(Statements);
    return Cleaner.HasChanged;
}
}
