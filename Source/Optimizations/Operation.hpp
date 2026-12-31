#pragma once

#include "MatchValues.hpp"

#include <limits>
#include <string>
#include <vector>

namespace Astra
{
struct OpenResults
{
    unsigned Register = 0;
    std::vector<int> Values;
};

struct Registers
{
    std::vector<int> Values;
    std::vector<int> Upvalues;
    OpenResults Open;
};

struct TemplateField
{
    int Key = MatchValues::Unknown;
    int Value = MatchValues::Unknown;

    bool operator==(const TemplateField &) const = default;
};

struct Operation
{
    static constexpr unsigned None = std::numeric_limits<unsigned>::max();

    Opcode Kind = Opcode::Nop;
    std::vector<int> Inputs;
    std::string Detail;
    std::vector<TemplateField> Fields;
    unsigned Count = 0;
    std::vector<unsigned> Outputs;

    bool IsBranch = false;
    bool IsInverted = false;
    unsigned Target = None;

    void Clear()
    {
        Kind = Opcode::Nop;
        Inputs.clear();
        Detail.clear();
        Fields.clear();
        Outputs.clear();
        Count = 0;
        IsBranch = false;
        IsInverted = false;
        Target = None;
    }
};

Opcode GeneralKind(Opcode Op);
bool IsQuiet(Opcode Op);
bool IsSilentFunction(const Prototype &Proto);
std::size_t OperationKey(const Instruction &Instr, const Prototype &Proto);

unsigned CreatedPrototype(const Instruction &Instr, const Prototype &Proto);

bool ReadOperation(const Prototype &Proto, unsigned Node, const Registers &State, MatchValues &Values,
                   Operation &Result);
}
