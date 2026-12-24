#include "AssignmentGrouper.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"

#include <algorithm>
#include <optional>

namespace Astra
{
namespace
{
bool Contains(const std::vector<unsigned> &Symbols, unsigned SymbolId)
{
    return std::find(Symbols.begin(), Symbols.end(), SymbolId) != Symbols.end();
}

bool ReadsAny(const std::string &Text, const std::vector<unsigned> &Symbols)
{
    auto Found = FindSymbols(Text);
    return std::any_of(Found.begin(), Found.end(), [&](unsigned SymbolId) { return Contains(Symbols, SymbolId); });
}

class AssignmentGrouper
{
public:
    explicit AssignmentGrouper(const FunctionState &Function) : Function(Function) {}

    void GroupList(StatementList &List)
    {
        for (std::size_t Index = 0; Index < List.size(); ++Index)
        {
            if (IsSimpleAssignment(List[Index]))
            {
                unsigned Target = List[Index].Targets[0];
                if (DeclaredAt(Target) && !Assigned.contains(Target))
                    GroupDeclarations(List, Index);
                else
                    GroupSwap(List, Index);
            }
            Assigned.insert(List[Index].Targets.begin(), List[Index].Targets.end());
            GroupList(List[Index].Body);
            GroupList(List[Index].ElseBody);
        }
    }

private:
    const FunctionState &Function;
    std::set<unsigned> Assigned;

    bool IsSimpleAssignment(const Statement &Current) const
    {
        return Current.Kind == StatementKind::Assign && Current.Targets.size() == 1 && !Current.IsTableConstructor &&
               !Current.IsListItem && !IsFunctionValue(Current.Text) &&
               !Function.Program.Symbols[Current.Targets[0]].IsBoxed;
    }

    std::optional<unsigned> DeclaredAt(unsigned SymbolId) const
    {
        auto Found = Function.DebugStarts.find(SymbolId);
        if (Found == Function.DebugStarts.end())
            return std::nullopt;
        return Found->second;
    }

    bool IsTemporary(unsigned SymbolId) const
    {
        const auto &Variable = Function.Program.Symbols[SymbolId];
        return !Variable.IsDebugName && !Variable.IsCaptured && !DeclaredAt(SymbolId);
    }

    // Declarations in a row

    void GroupDeclarations(StatementList &List, std::size_t Index)
    {
        std::vector<unsigned> Targets{List[Index].Targets[0]};
        const auto Start = DeclaredAt(Targets[0]);
        std::string Values = List[Index].Text;
        std::size_t Next = Index + 1;
        for (; Next < List.size() && IsSimpleAssignment(List[Next]); ++Next)
        {
            unsigned Target = List[Next].Targets[0];
            if (DeclaredAt(Target) != Start || Assigned.contains(Target) || Contains(Targets, Target) ||
                ReadsAny(List[Next].Text, Targets))
                break;
            Targets.push_back(Target);
            Values += ", " + List[Next].Text;
        }
        if (Targets.size() > 1)
            Merge(List, Index, Next, std::move(Targets), std::move(Values));
    }

    // Swapped values

    void GroupSwap(StatementList &List, std::size_t Index)
    {
        if (Function.Proto.Locals.empty() || !IsTemporary(List[Index].Targets[0]))
            return;
        std::vector<unsigned> Targets;
        std::vector<unsigned> Temporaries;
        std::vector<unsigned> Direct;
        std::string Values;
        std::size_t Next = Index;
        for (; Next < List.size() && IsSimpleAssignment(List[Next]); ++Next)
        {
            const auto &Current = List[Next];
            unsigned Target = Current.Targets[0];
            bool IsFirstMove = !Temporaries.empty() && Current.Text == SymbolPlaceholder(Temporaries.front());
            if (IsFirstMove || ReadsAny(Current.Text, Direct))
                break;
            if (DeclaredAt(Target) && Assigned.contains(Target) && !Contains(Direct, Target))
                Direct.push_back(Target);
            else if (IsTemporary(Target))
                Temporaries.push_back(Target);
            else
                break;
            Targets.push_back(Target);
            Values += (Values.empty() ? "" : ", ") + Current.Text;
        }

        for (unsigned Temporary : Temporaries)
        {
            if (Next >= List.size() || !IsMoveFrom(List[Next], Temporary) || Contains(Direct, List[Next].Targets[0]) ||
                !IsUsedTwice(List, Index, Temporary))
                return;
            std::replace(Targets.begin(), Targets.end(), Temporary, List[Next].Targets[0]);
            ++Next;
        }
        if (Targets.size() > 1)
            Merge(List, Index, Next, std::move(Targets), std::move(Values));
    }

    bool IsMoveFrom(const Statement &Current, unsigned Temporary) const
    {
        return IsSimpleAssignment(Current) && Current.Text == SymbolPlaceholder(Temporary) &&
               DeclaredAt(Current.Targets[0]) && Assigned.contains(Current.Targets[0]);
    }

    static bool IsUsedTwice(const StatementList &List, std::size_t Index, unsigned Temporary)
    {
        return std::count_if(List.begin() + std::ptrdiff_t(Index), List.end(),
                             [&](const Statement &Current) { return MentionsSymbol(Current, Temporary); }) == 2;
    }

    static void Merge(StatementList &List, std::size_t Index, std::size_t End, std::vector<unsigned> Targets,
                      std::string Values)
    {
        List[Index].Targets = std::move(Targets);
        List[Index].Text = std::move(Values);
        List[Index].IsPure = false;
        List.erase(List.begin() + std::ptrdiff_t(Index + 1), List.begin() + std::ptrdiff_t(End));
    }
};
}

void GroupAssignments(const FunctionState &Function, StatementList &Statements)
{
    AssignmentGrouper(Function).GroupList(Statements);
}
}
