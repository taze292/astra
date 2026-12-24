#pragma once

#include "FunctionState.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Astra
{
unsigned FollowJumps(const FunctionState &Function, unsigned Pc);

bool IsSameExit(const FunctionState &Function, unsigned LeftPc, unsigned RightPc);

unsigned FindLoopTail(const FunctionState &Function, const Instruction &Prepare);

struct LoopRanges
{
    std::vector<unsigned> WhileLoops;
    std::vector<unsigned> AllLoops;
};

LoopRanges FindLoops(const FunctionState &Function);

void CheckNumericLoop(const FunctionState &Function, unsigned Head, unsigned Tail);
std::string FindGenericLoopProblem(const FunctionState &Function, unsigned Head, unsigned Tail,
                                   bool AllowRepeatedTails);

unsigned LoopVariableCount(const Instruction &Tail);

std::string LoopVariableName(unsigned Index);

struct LoopNodes
{
    unsigned Head;
    unsigned Tail;
    bool IsForLoop;
};

unsigned FindLoopExit(const FunctionState &Function, const LoopNodes &Loop);

std::optional<std::vector<unsigned>> FindMovableDefaults(const FunctionState &Function, const LoopNodes &Loop,
                                                         unsigned Exit);
}
