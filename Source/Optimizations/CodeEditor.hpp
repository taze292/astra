#pragma once

#include "Bytecode.hpp"

#include <limits>
#include <vector>

namespace Astra
{
struct NewInstruction
{
    static constexpr unsigned None = std::numeric_limits<unsigned>::max();

    Instruction Instr;
    unsigned OldNode = None;
    unsigned OldTarget = None;
    unsigned InnerTarget = None;
};

struct CodeChange
{
    unsigned First = 0;
    unsigned End = 0;
    std::vector<NewInstruction> Code;
};

Instruction MakeInstruction(Opcode Op, unsigned A, unsigned B = 0, unsigned C = 0);
Instruction LoadValue(Prototype &Proto, unsigned Register, const Constant &Value);

unsigned AddConstant(Prototype &Proto, const Constant &Value);
Constant MakeNumber(double Number);
Constant MakeText(std::string Text);

unsigned TargetNode(const Prototype &Proto, const Instruction &Instr);

void ChangeCode(Prototype &Proto, const std::vector<CodeChange> &Changes);
}
