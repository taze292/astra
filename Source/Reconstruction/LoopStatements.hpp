#pragma once

#include "FunctionState.hpp"

#include <string>

namespace Astra
{
Statement MakeNumericLoop(FunctionState &Function, const Instruction &Prepare, unsigned BodyPc);
Statement MakeGenericLoop(FunctionState &Function, const Instruction &Prepare, const Instruction &Tail,
                          unsigned BodyPc);

std::string StartNumericLoop(const FunctionState &Function, const Instruction &Prepare, StatementList &Out);
std::string ContinueNumericLoop(const FunctionState &Function, const Instruction &Tail, StatementList &Out);

void StartGenericLoop(FunctionState &Function, const Instruction &Prepare, unsigned VariableCount, StatementList &Out);
std::string ContinueGenericLoop(const FunctionState &Function, const Instruction &Tail, StatementList &Out);
}
