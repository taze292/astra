#include "StatementSpacing.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
enum class StatementGroup
{
    Locals,
    Services,
    Modules,
    Actions,
    Exit,
    Block
};

struct Paragraph
{
    std::size_t First = 0;
    std::size_t Count = 1;
    StatementGroup Group = StatementGroup::Block;
    std::string Receiver;
    bool StartsWithLocal = false;
};

// Looking at one statement

bool HasFunction(const Statement &Current)
{
    return Current.Kind == StatementKind::Function || Current.Kind == StatementKind::Class ||
           Current.Text.find("function(") != std::string::npos;
}

bool IsFunctionDefinition(const Statement &Current)
{
    return Current.Kind == StatementKind::Function || Current.Kind == StatementKind::Class ||
           (Current.Kind == StatementKind::Assign && IsFunctionValue(Current.Text));
}

bool HasInnerStatements(const Statement &Current)
{
    return Current.Kind == StatementKind::If || Current.Kind == StatementKind::Block || IsLoop(Current.Kind);
}

std::string FirstLine(const Statement &Current)
{
    return Current.Text.substr(0, Current.Text.find('\n'));
}

std::string ReceiverOf(const Statement &Current)
{
    if (!Current.Text.starts_with(SymbolStart))
        return {};
    return Current.Text.substr(0, Current.Text.find(SymbolEnd) + 1);
}

std::string WrittenTarget(const Statement &Current)
{
    if (Current.Kind == StatementKind::Assign)
        return SymbolPlaceholder(Current.Targets[0]);
    const std::size_t Equals = Current.Text.find("= ");
    if (Equals == std::string::npos || Current.Text.find(' ') > Equals)
        return {};
    const std::string Target = Current.Text.substr(0, Current.Text.find(' '));
    return IsPrefixExpression(Target) ? Target : std::string();
}

// Splitting a list of statements into paragraphs

class ParagraphFinder
{
public:
    ParagraphFinder(const StatementList &List, const DeclarationPlaces &DeclaredBefore,
                    const std::set<unsigned> &DeclaredOutside)
        : List(List), DeclaredBefore(DeclaredBefore), DeclaredOutside(DeclaredOutside)
    {
    }

    std::vector<bool> Find()
    {
        for (std::size_t Index = 0; Index < List.size(); ++Index)
            AddStatement(Index);
        JoinWhere([&](Paragraph &First, Paragraph &Second) { return JoinsNewObject(First, Second); });
        JoinWhere([&](Paragraph &First, Paragraph &Second) { return JoinsAction(First, Second); });
        JoinWhere([&](Paragraph &First, Paragraph &Second) { return JoinsExit(First, Second); });
        JoinWhere([&](Paragraph &First, Paragraph &Second) { return JoinsLocal(First, Second); });
        JoinWhere([&](Paragraph &First, Paragraph &Second) { return JoinsBlock(First, Second); });

        std::vector<bool> Starts(List.size());
        for (const auto &Current : Paragraphs)
            Starts[Current.First] = true;
        return Starts;
    }

private:
    const StatementList &List;
    const DeclarationPlaces &DeclaredBefore;
    const std::set<unsigned> &DeclaredOutside;
    std::set<unsigned> DeclaredHere;
    std::vector<Paragraph> Paragraphs;

    void AddStatement(std::size_t Index)
    {
        const auto &Current = List[Index];
        if (auto Found = DeclaredBefore.find(&Current); Found != DeclaredBefore.end())
            DeclaredHere.insert(Found->second.begin(), Found->second.end());

        Paragraph Next;
        Next.First = Index;
        Next.Group = FindGroup(Current);
        Next.StartsWithLocal = Next.Group != StatementGroup::Actions;
        if (Next.Group == StatementGroup::Actions && Current.Kind == StatementKind::Raw)
            Next.Receiver = ReceiverOf(Current);
        DeclaredHere.insert(Current.Targets.begin(), Current.Targets.end());

        if (!Paragraphs.empty() && IsSameGroup(Paragraphs.back(), Next))
        {
            ++Paragraphs.back().Count;
            Paragraphs.back().Receiver = Next.Receiver;
        }
        else
            Paragraphs.push_back(std::move(Next));
    }

    StatementGroup FindGroup(const Statement &Current) const
    {
        if (HasInnerStatements(Current) || HasFunction(Current))
            return StatementGroup::Block;
        if (EndsList(Current.Kind))
            return StatementGroup::Exit;
        if ((Current.HasAllValues && Current.Kind == StatementKind::Raw) ||
            Current.Text.find('\n') != std::string::npos)
            return StatementGroup::Block;
        if (Current.Kind == StatementKind::Raw)
            return StatementGroup::Actions;

        const bool IsNew =
            std::any_of(Current.Targets.begin(), Current.Targets.end(), [&](unsigned SymbolId)
                        { return !DeclaredOutside.contains(SymbolId) && !DeclaredHere.contains(SymbolId); });
        if (!IsNew)
            return StatementGroup::Actions;
        if (Current.Text.find(":GetService(") != std::string::npos)
            return StatementGroup::Services;
        if (RemoveOuterParentheses(Current.Text).starts_with("require("))
            return StatementGroup::Modules;
        return StatementGroup::Locals;
    }

    static bool IsSameGroup(const Paragraph &Previous, const Paragraph &Next)
    {
        if (Previous.Group != Next.Group || Next.Group == StatementGroup::Block || Next.Group == StatementGroup::Exit)
            return false;
        return Previous.Receiver.empty() || Next.Receiver.empty() || Previous.Receiver == Next.Receiver;
    }

    // Joining paragraphs

    template <typename Rule> void JoinWhere(const Rule &ShouldJoin)
    {
        std::vector<Paragraph> Joined;
        for (auto &Next : Paragraphs)
        {
            if (Joined.empty() || !ShouldJoin(Joined.back(), Next))
            {
                Joined.push_back(std::move(Next));
                continue;
            }
            auto &Previous = Joined.back();
            Previous.Count += Next.Count;
            Previous.Group = Next.Group;
            Previous.Receiver = std::move(Next.Receiver);
        }
        Paragraphs = std::move(Joined);
    }

    const Statement &LastOf(const Paragraph &Current) const
    {
        return List[Current.First + Current.Count - 1];
    }

    bool JoinsNewObject(Paragraph &Locals, Paragraph &Actions) const
    {
        if (Locals.Group != StatementGroup::Locals || Actions.Group != StatementGroup::Actions ||
            Actions.Receiver.empty() || ReceiverOf(List[Actions.First]) != WrittenTarget(LastOf(Locals)))
            return false;
        if (Locals.Count <= 2)
            return true;
        --Locals.Count;
        --Actions.First;
        ++Actions.Count;
        Actions.StartsWithLocal = true;
        return false;
    }

    static bool JoinsAction(const Paragraph &First, const Paragraph &Second)
    {
        const bool AreActions = First.Group == StatementGroup::Actions && Second.Group == StatementGroup::Actions;
        return AreActions && !Second.StartsWithLocal && (First.Count == 1 || Second.Count == 1);
    }

    static bool JoinsExit(const Paragraph &First, const Paragraph &Second)
    {
        const bool IsSingleLine = First.Count == 1 && First.Group != StatementGroup::Block;
        return IsSingleLine && Second.Group == StatementGroup::Exit;
    }

    bool JoinsLocal(const Paragraph &Locals, const Paragraph &Next) const
    {
        if (Locals.Group != StatementGroup::Locals)
            return false;
        const std::string Name = WrittenTarget(LastOf(Locals));
        const auto &User = List[Next.First];
        if ((Next.Group == StatementGroup::Actions || Next.Group == StatementGroup::Exit) && !Next.StartsWithLocal)
            return (Locals.Count == 1 && IsMentioned(Name, Next)) ||
                   (Locals.Count == 2 && Next.Count == 1 && User.Text.find(Name) != std::string::npos);
        if (Locals.Count != 1 || Next.Group != StatementGroup::Block || IsFunctionDefinition(User))
            return false;
        return HasInnerStatements(User) ? MentionsSymbol(User, LastOf(Locals).Targets[0])
                                        : FirstLine(User).find(Name) != std::string::npos;
    }

    bool IsMentioned(const std::string &Name, const Paragraph &Users) const
    {
        auto First = List.begin() + std::ptrdiff_t(Users.First);
        return std::any_of(First, First + std::ptrdiff_t(Users.Count),
                           [&](const Statement &Current) { return Current.Text.find(Name) != std::string::npos; });
    }

    bool JoinsBlock(const Paragraph &First, const Paragraph &Second) const
    {
        const auto &Before = LastOf(First);
        const auto &After = List[Second.First];
        if (First.Group == StatementGroup::Actions && First.Count == 1 && Second.Group == StatementGroup::Block)
            return IsTested(WrittenTarget(Before), After);
        if (First.Group != StatementGroup::Block || Second.Group != StatementGroup::Actions || Second.Count != 1)
            return false;
        const bool IsNewTable = Before.Kind == StatementKind::Assign && !IsFunctionDefinition(Before) &&
                                ReceiverOf(After) == WrittenTarget(Before);
        return IsNewTable || IsTested(WrittenTarget(After), Before);
    }

    static bool IsTested(const std::string &Target, const Statement &Block)
    {
        return !Target.empty() && HasInnerStatements(Block) && Block.Text.find(Target) != std::string::npos;
    }
};
}

std::vector<bool> FindParagraphStarts(const StatementList &List, const DeclarationPlaces &DeclaredBefore,
                                      const std::set<unsigned> &DeclaredOutside)
{
    return ParagraphFinder(List, DeclaredBefore, DeclaredOutside).Find();
}
}
