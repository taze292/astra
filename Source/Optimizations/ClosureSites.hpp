#pragma once

#include "ControlFlow.hpp"
#include "FunctionMatcher.hpp"

#include <functional>
#include <map>
#include <tuple>
#include <vector>

namespace Astra
{
struct ClosureSite
{
    unsigned Creator = 0;
    unsigned Node = 0;
    unsigned Count = 0;
};

struct Variable
{
    unsigned Prototype = 0;
    bool IsRegister = false;
    unsigned Index = 0;
    bool CanChange = false;
};

using FlowOf = std::function<const ControlFlow &(unsigned)>;

class ClosureSites
{
public:
    ClosureSites(const Chunk &Parsed, FlowOf Flow);

    const ClosureSite &SiteOf(unsigned Prototype) const
    {
        return Sites[Prototype];
    }

    std::vector<unsigned> AncestorsOf(unsigned Prototype) const;
    bool IsVisible(unsigned Helper, unsigned Creator, unsigned Node) const;
    std::vector<UpvalueSource> FindUpvalues(unsigned Helper, unsigned Caller, unsigned Node) const;

private:
    const Chunk &Parsed;
    FlowOf Flow;
    std::vector<ClosureSite> Sites;

    mutable std::map<std::tuple<unsigned, unsigned, unsigned, bool>, std::vector<bool>> ChangedNodes;

    Variable OriginOf(unsigned Prototype, unsigned Upvalue, unsigned Creator) const;
    bool KeepsVariable(const Variable &Captured, unsigned Start, unsigned Node) const;
    std::vector<bool> FindChangedNodes(const Variable &Captured, unsigned Start) const;
};

bool CreatesFunction(Opcode Op);
RegisterSet SharedRegisters(const Prototype &Proto);
bool Overwrites(const Instruction &Instr, const Prototype &Proto, unsigned Register);
}
