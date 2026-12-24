#include "VariableScopes.hpp"

#include "Placeholders.hpp"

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
        Path.push_back(&List);
        for (const auto &Current : List)
        {
            for (unsigned SymbolId : Current.OuterVariables)
                AddUse(SymbolId);
            for (unsigned SymbolId : FindSymbols(Current.Text))
                AddUse(SymbolId);
            for (unsigned SymbolId : Current.Targets)
                AddUse(SymbolId);
            VisitList(Current.Body);
            VisitList(Current.ElseBody);
        }
        Path.pop_back();
    }

    std::map<unsigned, const StatementList *> InnermostLists() const
    {
        std::map<unsigned, const StatementList *> Result;
        for (const auto &[SymbolId, Lists] : CommonPaths)
            Result[SymbolId] = Lists.back();
        return Result;
    }

private:
    std::vector<const StatementList *> Path;
    std::map<unsigned, std::vector<const StatementList *>> CommonPaths;

    void AddUse(unsigned SymbolId)
    {
        auto [Found, IsNew] = CommonPaths.emplace(SymbolId, Path);
        if (IsNew)
            return;
        auto &Common = Found->second;
        auto Difference = std::mismatch(Common.begin(), Common.end(), Path.begin(), Path.end());
        Common.erase(Difference.first, Common.end());
    }
};
}

std::map<unsigned, const StatementList *> FindScopes(const StatementList &Statements)
{
    ScopeFinder Finder;
    Finder.VisitList(Statements);
    return Finder.InnermostLists();
}
}
