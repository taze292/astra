#pragma once

#include "FunctionState.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Astra
{
class JumpFlags
{
public:
    explicit JumpFlags(FunctionState &Function) : Function(Function) {}

    unsigned Get(unsigned Block, bool IsContinue);

    std::string AnySet(const std::vector<unsigned> &Symbols);
    std::string NoneSet(const std::vector<unsigned> &Symbols);

    void AddFirstValues(StatementList &Statements) const;

private:
    FunctionState &Function;
    std::map<std::pair<unsigned, bool>, unsigned> Known;
    std::set<unsigned> Used;
};
}
