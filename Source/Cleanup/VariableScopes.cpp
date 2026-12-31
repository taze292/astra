#include "VariableScopes.hpp"

#include "Placeholders.hpp"
#include "SymbolMap.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
class ScopeFinder
{
public:
    void VisitList(const StatementList &List)
    {
        const std::size_t Outer = Current;
        Current = Lists.size();
        Lists.push_back(Lists.empty() ? Place{&List}
                                      : Place{&List, Outer, Lists[Outer].Depth + 1, Lists[Outer].Position});
        const std::size_t Own = Current;
        for (std::size_t Index = 0; Index < List.size(); ++Index)
        {
            const auto &Inner = List[Index];
            Lists[Own].Position = Index;
            for (unsigned SymbolId : Inner.OuterVariables)
                AddUse(SymbolId);
            ForEachSymbolIn(Inner.Text, [&](unsigned SymbolId) { AddUse(SymbolId); });
            for (unsigned SymbolId : Inner.Targets)
                AddUse(SymbolId);
            if (!Inner.Body.empty())
                VisitList(Inner.Body);
            if (!Inner.ElseBody.empty())
                VisitList(Inner.ElseBody);
        }
        Current = Outer;
    }

    std::vector<VariableScope> Scopes()
    {
        std::vector<VariableScope> Result;
        Result.reserve(Uses.Entries.size());
        for (const auto &[SymbolId, Found] : Uses.Entries)
            Result.push_back({SymbolId, Lists[Found.Common].List, Found.FirstUse});
        std::ranges::sort(Result, {}, &VariableScope::SymbolId);
        return Result;
    }

private:
    static constexpr std::size_t None = ~std::size_t(0);

    struct Place
    {
        const StatementList *List = nullptr;
        std::size_t Outer = 0;
        std::size_t Depth = 0;
        std::size_t PositionInOuter = 0;
        std::size_t Position = 0;
    };

    struct Use
    {
        std::size_t Common = None;
        std::size_t FirstUse = 0;
    };

    std::vector<Place> Lists;
    std::size_t Current = 0;
    SymbolMap<Use> Uses;

    void AddUse(unsigned SymbolId)
    {
        auto &Known = Uses[SymbolId];
        if (Known.Common == None)
        {
            Known = {Current, Lists[Current].Position};
            return;
        }
        std::size_t Other = Current;
        while (Lists[Other].Depth > Lists[Known.Common].Depth)
            Other = Lists[Other].Outer;
        while (Known.Common != Other)
        {
            if (Lists[Known.Common].Depth == Lists[Other].Depth)
                Other = Lists[Other].Outer;
            Known.FirstUse = Lists[Known.Common].PositionInOuter;
            Known.Common = Lists[Known.Common].Outer;
        }
    }
};
}

const VariableScope *VariableScopes::Find(unsigned SymbolId) const
{
    const auto Found = std::ranges::lower_bound(Scopes, SymbolId, {}, &VariableScope::SymbolId);
    return Found == Scopes.end() || Found->SymbolId != SymbolId ? nullptr : &*Found;
}

VariableScopes FindScopes(const StatementList &Statements)
{
    ScopeFinder Finder;
    Finder.VisitList(Statements);
    return VariableScopes(Finder.Scopes());
}
}
