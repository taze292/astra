#pragma once

#include "CodeBlocks.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Astra
{
struct KnownValue
{
    enum class Content : std::uint64_t
    {
        NotReached,
        Nil,
        Boolean,
        Number,
        String,
        Unknown
    };

    Content Kind = Content::NotReached;

    union
    {
        double Number = 0;
        const std::string *Text;
    };

    KnownValue(Content Kind = Content::NotReached, double Number = 0) : Kind(Kind), Number(Number) {}

    explicit KnownValue(const std::string &Text) : Kind(Content::String), Text(&Text) {}

    bool operator==(const KnownValue &Other) const;
    bool IsEqualTo(const KnownValue &Other) const;

    bool IsKnown() const
    {
        return Kind != Content::NotReached && Kind != Content::Unknown;
    }

    bool IsTrue() const
    {
        return Kind != Content::Nil && (Kind != Content::Boolean || Number != 0);
    }
};

using ValueList = std::vector<KnownValue>;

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
    KnownValues(const Prototype &Proto, const std::vector<CodeBlock> &Blocks, AnalysisBudget &Budget, bool IsThorough);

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
    const bool IsThorough;

    RegisterSet Captured;
    ValueList Starts;
    std::vector<bool> Reached;
    std::vector<std::uint64_t> CanChange;
    BlockQueue Pending;
    ValueList Latest;
    ValueList Learned;

    void Run(unsigned Block, ValueList &Values) const;
    bool CanLearn(unsigned Block) const;
    void Reach(unsigned Block, const ValueList &Values);
    void Visit(unsigned Block);
};
}
