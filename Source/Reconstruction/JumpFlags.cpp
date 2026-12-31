#include "JumpFlags.hpp"

#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "VariableScopes.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
void RemoveAssignments(StatementList &List, const std::set<unsigned> &Symbols)
{
    std::erase_if(List, [&](const Statement &Current)
                  { return Current.Kind == StatementKind::Assign && Symbols.contains(Current.Targets.front()); });
    for (auto &Current : List)
    {
        RemoveAssignments(Current.Body, Symbols);
        RemoveAssignments(Current.ElseBody, Symbols);
    }
}

using ListSymbols = std::map<const StatementList *, std::vector<unsigned>>;

void AddAssignments(StatementList &List, const ListSymbols &Symbols)
{
    for (auto &Current : List)
    {
        AddAssignments(Current.Body, Symbols);
        AddAssignments(Current.ElseBody, Symbols);
    }
    const auto Found = Symbols.find(&List);
    if (Found == Symbols.end())
        return;
    for (unsigned SymbolId : Found->second)
    {
        auto First =
            std::ranges::find_if(List, [&](const Statement &Current) { return MentionsSymbol(Current, SymbolId); });
        List.insert(First, MakeAssignment(SymbolId, "false"));
    }
}
}

unsigned JumpFlags::Get(unsigned Block, bool IsContinue)
{
    auto [Found, IsNew] = Known.emplace(std::pair(Block, IsContinue), None);
    if (IsNew)
        Found->second =
            Function.Program.AddSymbol(IsContinue ? "ShouldContinue" : "ShouldSkip", Function.Id, {.MustKeep = true});
    return Found->second;
}

std::string JumpFlags::AnySet(const std::vector<unsigned> &Symbols)
{
    Used.insert(Symbols.begin(), Symbols.end());
    std::vector<std::string> Texts;
    for (unsigned SymbolId : Symbols)
        Texts.push_back(SymbolPlaceholder(SymbolId));
    return Join(Texts, " or ");
}

std::string JumpFlags::NoneSet(const std::vector<unsigned> &Symbols)
{
    return "not (" + AnySet(Symbols) + ")";
}

void JumpFlags::AddFirstValues(StatementList &Statements) const
{
    std::set<unsigned> Unused;
    for (const auto &[Key, SymbolId] : Known)
        if (!Used.contains(SymbolId))
            Unused.insert(SymbolId);
    if (!Unused.empty())
        RemoveAssignments(Statements, Unused);
    if (Used.empty())
        return;

    ListSymbols Flags;
    for (const auto &[SymbolId, List, FirstUse] : FindScopes(Statements))
        if (Used.contains(SymbolId))
            Flags[List].push_back(SymbolId);
    AddAssignments(Statements, Flags);
}
}
