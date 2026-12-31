#pragma once

#include "FunctionState.hpp"

#include <string>

namespace Astra
{
Statement MakeNumericLoop(FunctionState &Function, const Instruction &Prepare, unsigned BodyPc);
Statement MakeGenericLoop(FunctionState &Function, const Instruction &Prepare, const Instruction &Tail,
                          unsigned BodyPc);

// What is known about the start, limit, and step of a numeric loop

struct LoopNumbers
{
    bool AreNumbers = false;
    double Step = 0;
};

std::string StartNumericLoop(FunctionState &Function, const Instruction &Prepare, const LoopNumbers &Known,
                             StatementList &Out);
std::string ContinueNumericLoop(const FunctionState &Function, const Instruction &Tail, const LoopNumbers &Known,
                                StatementList &Out);

void StartGenericLoop(FunctionState &Function, const Instruction &Prepare, unsigned VariableCount, StatementList &Out);
std::string ContinueGenericLoop(const FunctionState &Function, const Instruction &Tail, StatementList &Out);
}
