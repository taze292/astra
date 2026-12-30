#pragma once

#include "ProgramState.hpp"

#include <limits>
#include <string>
#include <vector>

namespace Astra
{
struct NameScope
{
    std::size_t First = 0;
    std::size_t End = std::numeric_limits<std::size_t>::max();

    bool Overlaps(const NameScope &Other) const
    {
        return First <= Other.End && Other.First <= End;
    }
};

struct ScopedSymbols
{
    std::vector<unsigned> InOrder;
    std::vector<NameScope> Scopes;
};

ScopedSymbols FindNameScopes(const ProgramState &Program, const std::string &Source);
}
