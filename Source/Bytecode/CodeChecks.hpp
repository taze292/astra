#pragma once

#include "Bytecode.hpp"

namespace Astra
{
void CheckTypeInformation(const Prototype &Proto, unsigned TypeVersion);
void CheckLines(const Prototype &Proto);

void CheckInstruction(const Instruction &Instr, const Prototype &Proto, unsigned Version, bool IsStrict);

void CheckConstants(const Prototype &Proto);
void CheckTables(const Chunk &Parsed, const Prototype &Proto);
void CheckFastCall(const Prototype &Proto, const Instruction &FastCall);
void CheckVariables(const Chunk &Parsed, const Prototype &Proto);

void CheckFunction(Chunk &Parsed, unsigned PrototypeId);
}
