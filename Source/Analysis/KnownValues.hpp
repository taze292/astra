#pragma once

#include "CodeBlocks.hpp"
#include "KnownValue.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Astra
{
bool HasPureTest(Opcode Op);
bool IsPureCalculation(const Instruction &Instr);
bool IsNumberCalculation(const Instruction &Instr);
bool IsAlwaysTrue(const Prototype &Proto, const CodeBlock &Block);

class BlockQueue
{
public:
    void Reset(std::size_t BlockCount);
    void Add(unsigned Block);
    unsigned TakeFirst();

private:
    std::vector<std::uint64_t> Waiting;
    std::size_t FirstGroup = 0;
};

class KnownValues
{
public:
    KnownValues(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget);

    void Find();

    bool IsReached(unsigned Block) const
    {
        return Reached[Block];
    }

    bool IsCaptured(unsigned Register) const
    {
        return Captured[Register];
    }

    ValueList Before(unsigned Block) const;
    ValueList After(unsigned Block) const;
    void Learn(unsigned Block, bool IsTaken, ValueList &Values) const;

    void Execute(const Instruction &Instr, ValueList &Values) const;
    bool CanSkip(const Instruction &Instr, const ValueList &Values) const;
    std::optional<bool> FindResult(unsigned Block, const ValueList &Values) const;

private:
    const Prototype &Proto;
    const std::vector<CodeBlock> &Blocks;
    AnalysisBudget &Budget;
    const unsigned Registers;
    const unsigned RegisterGroups;
    const bool TracksTests;

    RegisterSet Captured;
    ValueList Starts;
    std::vector<bool> Reached;
    std::vector<std::uint64_t> CanChange;
    BlockQueue Pending;
    ValueList Latest;
    ValueList Learned;

    void Run(unsigned Block, ValueList &Values) const;
    bool CanLearn(unsigned Block) const;
    void LearnValue(unsigned Block, unsigned Register, const KnownValue &Value, ValueList &Values) const;
    static void Share(unsigned Register, ValueList &Values);
    void ShareRead(const Instruction &Instr, ValueList &Values) const;
    KnownValue ChooseValue(const Instruction &Instr, const KnownValue &Left, const KnownValue &Right) const;
    KnownValue FindValue(const Instruction &Instr, ValueList &Values) const;
    KnownValue Keep(const KnownValue &Value) const;
    bool CanRunOtherCode(const Instruction &Instr, const ValueList &Values) const;
    void Reach(unsigned Block, const ValueList &Values);
    void Visit(unsigned Block);
};
}
