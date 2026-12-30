#include "FinalCleanup.hpp"

#include "CompoundAssignment.hpp"
#include "EvaluationOrder.hpp"
#include "ExpressionSimplifier.hpp"
#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"
#include "Words.hpp"

#include <algorithm>
#include <iterator>

namespace Astra
{
namespace
{
constexpr std::size_t MaxMovedStatements = 6;
constexpr std::ptrdiff_t MaxElseIfs = 50;

// Compound assignments

bool IsSimpleTarget(const std::string &Target)
{
    if (IsIdentifier(Target))
        return true;
    const std::size_t NameEnd = Target.starts_with(SymbolStart) ? Target.find(SymbolEnd) + 1 : 0;
    if (NameEnd == 0 || NameEnd == Target.size())
        return NameEnd != 0;
    if (Target[NameEnd] == '.')
        return IsIdentifier(Target.substr(NameEnd + 1));
    if (Target[NameEnd] != '[' || FindClosingBracket(Target, NameEnd) != Target.size() - 1)
        return false;
    const std::string Key = Target.substr(NameEnd + 1, Target.size() - NameEnd - 2);
    return IsLiteral(Key) || AsSymbol(Key);
}

bool RunsNothing(const std::string &Condition, const FunctionState &Function)
{
    return Condition.find_first_of("+-*/%^#<>=.") == std::string::npos &&
           !RunsCodeBefore(Condition, Function.ImportPaths);
}

// Names for loops

std::string LoopList(const std::string &Header)
{
    constexpr std::string_view NoState = ", nil, nil";
    std::string List = Header.substr(Header.find(" in ") + 4);
    if (List.ends_with(NoState))
        List.resize(List.size() - NoState.size());
    for (const std::string Iterator : {"pairs(", "ipairs("})
        if (List.starts_with(Iterator) && List.ends_with(')'))
            List = List.substr(Iterator.size(), List.size() - Iterator.size() - 1);
    return List;
}

std::string LastName(const std::string &Header, const ProgramState &Program)
{
    std::string List = LoopList(Header);
    constexpr std::string_view AllChildren = ":GetChildren()";
    if (List.ends_with(AllChildren))
    {
        const std::string Parent = List.substr(0, List.size() - AllChildren.size());
        const auto Variable = AsSymbol(Parent);
        const std::string Name =
            Variable ? Program.Symbols[*Variable].OriginalName : Parent.substr(Parent.find_last_of(".") + 1);
        if (IsIdentifier(Name) && !SingularName(Name).empty())
            return Name;
    }
    if (const auto Variable = AsSymbol(List))
        return Program.Symbols[*Variable].OriginalName;
    if (!IsPrefixExpression(List))
        return {};
    if (List.ends_with("()"))
        List.resize(List.size() - 2);
    if (List.ends_with("\")") && List.find('\"') == List.rfind('\"', List.size() - 3))
        return List.substr(List.find('"') + 1, List.rfind('"') - List.find('"') - 1);
    std::size_t Start = List.size();
    while (Start > 0 && IsNameCharacter(List[Start - 1]))
        --Start;
    std::string Name = List.substr(Start);
    if (Name.starts_with("Get") || Name.starts_with("get"))
        Name.erase(0, 3);
    return Name;
}

std::string FindTag(const std::string &Header)
{
    const std::string Method = ":GetTagged(\"";
    const std::size_t Start = Header.find(Method);
    if (Start == std::string::npos)
        return {};
    const std::string Tag =
        Header.substr(Start + Method.size(), Header.find('"', Start + Method.size()) - Start - Method.size());
    return IsIdentifier(Tag) ? Tag : std::string();
}

void LinkToTable(FunctionState &Function, const Statement &Loop)
{
    const bool IsArray = Loop.Text.find(" in ipairs(") != std::string::npos;
    const auto Table = AsSymbol(LoopList(Loop.Text));
    if (!Table)
        return;
    if (!IsArray)
        Function.Program.Evidence.AddKey(*Table, Loop.Targets[0]);
    if (Loop.Targets.size() > 1)
        Function.Program.Evidence.AddItem(*Table, Loop.Targets[1]);
}

bool CountsItems(const std::string &Header)
{
    const std::string List = LoopList(Header);
    if (Header.find(" in ipairs(") != std::string::npos)
        return true;
    for (const char *Ending : {":GetChildren()", ":GetDescendants()", ":GetPlayers()"})
        if (List.ends_with(Ending))
            return true;
    return false;
}

// Statements that do nothing

bool IsEmptyIf(const Statement &Current)
{
    return Current.Kind == StatementKind::If && Current.Body.empty() && Current.ElseBody.empty();
}

bool WritesItself(const Statement &Current)
{
    if (Current.Kind == StatementKind::Raw)
    {
        const std::size_t Equals = Current.Text.find(" = ");
        if (Equals == std::string::npos)
            return false;
        const std::string Target = Current.Text.substr(0, Equals);
        return AsSymbol(Target) && Target == Current.Text.substr(Equals + 3);
    }
    return Current.Kind == StatementKind::Assign && Current.Targets.size() == 1 &&
           Current.Text == SymbolPlaceholder(Current.Targets[0]);
}

void KeepOnlyCall(Statement &Current)
{
    std::string Condition = RemoveOuterParentheses(Current.Text);
    while (Condition.starts_with("not "))
        Condition = RemoveOuterParentheses(Condition.substr(4));
    if (!IsPrefixExpression(Condition) || !Condition.ends_with(')'))
        return;
    Current = MakeStatement(StatementKind::Raw, std::move(Condition));
    Current.IsCall = true;
}

// The end of a loop

std::size_t CountStatements(StatementList::const_iterator First, StatementList::const_iterator Last)
{
    std::size_t Count = 0;
    for (auto Current = First; Current != Last; ++Current)
        ForEachInside(*Current, [&](const Statement &) { ++Count; });
    return Count;
}

bool OnlySkipsRound(const Statement &Current)
{
    return Current.Kind == StatementKind::If && Current.ElseBody.empty() && Current.Body.size() == 1 &&
           Current.Body[0].Kind == StatementKind::Continue;
}

void TurnAroundLastCheck(StatementList &Body)
{
    if (Body.empty() || (Body.back().Kind != StatementKind::Return && Body.back().Kind != StatementKind::Break))
        return;
    const auto Check = std::find_if(Body.rbegin(), Body.rend(), OnlySkipsRound);
    if (Check == Body.rend())
        return;

    const auto First = Check.base();
    if (CountStatements(First, Body.end()) > MaxMovedStatements)
        return;
    Check->Text = SimplifyCondition(NegateCondition(Check->Text));
    Check->Body.assign(std::make_move_iterator(First), std::make_move_iterator(Body.end()));
    Body.erase(First, Body.end());
}

bool EndsRound(const Statement &Current)
{
    return Current.Kind == StatementKind::If && Current.ElseBody.empty() && !Current.Body.empty() &&
           Current.Body.back().Kind == StatementKind::Continue;
}

bool CanUseElse(const StatementList &List, std::size_t Index)
{
    const auto &Check = List[Index];
    if (!EndsRound(Check) || OnlySkipsRound(Check) || Index + 1 == List.size())
        return false;
    const auto Rest = List.begin() + std::ptrdiff_t(Index + 1);
    if (std::any_of(Rest, List.end(), EndsRound))
        return false;
    const bool IsElseIf = Index + 2 == List.size() && Rest->Kind == StatementKind::If;
    return IsElseIf || CountStatements(Rest, List.end()) < CountStatements(Check.Body.begin(), Check.Body.end());
}

void UseElse(StatementList &List)
{
    if (std::ranges::count_if(List, EndsRound) > MaxElseIfs)
        return;
    for (std::size_t Index = List.size(); Index-- > 0;)
    {
        if (!CanUseElse(List, Index))
            continue;
        const auto Rest = List.begin() + std::ptrdiff_t(Index + 1);
        List[Index].Body.pop_back();
        List[Index].ElseBody.assign(std::make_move_iterator(Rest), std::make_move_iterator(List.end()));
        List.erase(Rest, List.end());
    }
    if (List.empty() || List.back().Kind != StatementKind::If)
        return;
    UseElse(List.back().Body);
    UseElse(List.back().ElseBody);
}
}

bool UseCompoundAssignments(StatementList &Statements)
{
    bool HasChanged = false;
    ForEachStatement(Statements,
                     [&](Statement &Current)
                     {
                         const std::size_t Equals = Current.Text.find(" = ");
                         if (Current.Kind != StatementKind::Raw || Equals == std::string::npos || Current.IsListItem)
                             return;
                         const std::string Target = Current.Text.substr(0, Equals);
                         if (!IsSimpleTarget(Target))
                             return;
                         const auto Found = FindCompoundValue(Target, Current.Text.substr(Equals + 3));
                         if (!Found)
                             return;
                         Current.Text = Target + " " + Found->Operator + " " + Found->Operand;
                         HasChanged = true;
                     });
    return HasChanged;
}

void RemoveEmptyStatements(FunctionState &Function, StatementList &Statements)
{
    for (auto &Current : Statements)
    {
        RemoveEmptyStatements(Function, Current.Body);
        RemoveEmptyStatements(Function, Current.ElseBody);
    }
    std::erase_if(Statements, [&](const Statement &Current)
                  { return WritesItself(Current) || (IsEmptyIf(Current) && RunsNothing(Current.Text, Function)); });
    for (auto &Current : Statements)
        if (IsEmptyIf(Current))
            KeepOnlyCall(Current);
}

void CleanUpLoopEnds(StatementList &Statements)
{
    ForEachStatement(Statements,
                     [](Statement &Current)
                     {
                         if (!IsLoop(Current.Kind))
                             return;
                         TurnAroundLastCheck(Current.Body);
                         UseElse(Current.Body);
                     });
}

void NameLoopVariables(FunctionState &Function, StatementList &Statements)
{
    ForEachStatement(Statements,
                     [&](Statement &Current)
                     {
                         if (Current.Kind != StatementKind::For)
                             return;
                         LinkToTable(Function, Current);
                         if (!Function.Settings.InferMemberNames || Current.Targets.size() != 2)
                             return;
                         if (CountsItems(Current.Text))
                             Function.Program.Evidence.Suggest(Current.Targets[0], "Index", NameSource::Definition);
                         if (const std::string Tag = FindTag(Current.Text); !Tag.empty())
                             Function.Program.Evidence.Suggest(Current.Targets[1], Tag, NameSource::Definition);
                         const auto &Variable = Function.Program.Symbols[Current.Targets[1]];
                         const std::string Name = SingularName(LastName(Current.Text, Function.Program));
                         if (Variable.OriginalName == "Value" && !Variable.IsDebugName && !Name.empty())
                             Function.Program.SetName(Current.Targets[1], Name);
                     });
}

void NameModules(FunctionState &Function, const StatementList &Statements)
{
    if (Function.Depth != 0 || Statements.empty())
        return;
    auto SetTableName = [&](std::optional<unsigned> SymbolId, const std::string &Name)
    {
        if (!SymbolId)
            return;
        const auto &Variable = Function.Program.Symbols[*SymbolId];
        if (HasNoName(Variable) && (Variable.TypeName.empty() || Variable.TypeName == "Table"))
            Function.Program.SetName(*SymbolId, Name);
    };

    if (Statements.back().Kind == StatementKind::Return)
        SetTableName(AsSymbol(Statements.back().Text), "Module");
    for (const auto &Current : Statements)
    {
        const std::string Table = Current.Text.substr(0, Current.Text.find('.'));
        if (Current.Kind == StatementKind::Raw && Current.Text == Table + ".__index = " + Table)
            SetTableName(AsSymbol(Table), "Class");
    }
}
}
