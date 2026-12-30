#pragma once

#include "CodeBlocks.hpp"

#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace Astra
{
struct KnownValue
{
    enum class Content
    {
        NotReached,
        Nil,
        Boolean,
        Number,
        String,
        Unknown
    };

    Content Kind = Content::NotReached;
    double Number = 0;
    std::string_view Text = {};

    bool operator==(const KnownValue &Other) const;

    bool IsKnown() const
    {
        return Kind != Content::NotReached && Kind != Content::Unknown;
    }

    bool IsTrue() const
    {
        return Kind != Content::Nil && (Kind != Content::Boolean || Number != 0);
    }

    bool IsEqualTo(const KnownValue &Other) const
    {
        return Kind == Other.Kind && Text == Other.Text && Number == Other.Number;
    }
};

using ValueList = std::vector<KnownValue>;

bool HasPureTest(Opcode Op);
bool IsPureCalculation(const Instruction &Instr);
bool IsNumberCalculation(const Instruction &Instr);
bool IsAlwaysTrue(const Prototype &Proto, const CodeBlock &Block);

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
    const bool IsThorough;

    std::vector<bool> Captured;
    ValueList Starts;
    std::vector<bool> Reached;
    std::set<unsigned> Pending;

    void Reach(unsigned Block, const ValueList &Values);
    void Visit(unsigned Block);
};
}
