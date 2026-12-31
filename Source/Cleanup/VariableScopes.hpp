#pragma once

#include "Statement.hpp"

#include <cstddef>
#include <vector>

namespace Astra
{
struct VariableScope
{
    unsigned SymbolId = 0;
    const StatementList *List = nullptr;
    std::size_t FirstUse = 0;
};

class VariableScopes
{
public:
    explicit VariableScopes(std::vector<VariableScope> Scopes) : Scopes(std::move(Scopes)) {}

    auto begin() const
    {
        return Scopes.begin();
    }

    auto end() const
    {
        return Scopes.end();
    }

    const VariableScope *Find(unsigned SymbolId) const;

private:
    std::vector<VariableScope> Scopes;
};

VariableScopes FindScopes(const StatementList &Statements);
}
