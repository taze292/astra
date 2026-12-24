#pragma once

#include "DecisionGraph.hpp"
#include "FunctionState.hpp"
#include "InstructionTranslator.hpp"

#include <optional>
#include <string>

namespace Astra
{
struct Calculation
{
    unsigned FirstNode;
    unsigned LastNode;
    bool EndsWithTest = false;
    StatementList Statements;
};

class ValueBuilder
{
public:
    ValueBuilder(FunctionState &Function, InstructionTranslator &Translator);

    bool Build(unsigned &Node, unsigned Limit, StatementList &Statements, bool IsNested = false);

    std::optional<Calculation> Read(unsigned FirstNode, unsigned Limit, bool IsFirst);

    std::optional<std::string> Reduce(StatementList Statements, const std::string &Text);

    bool IsUnusedAfter(const Calculation &Code, unsigned Next, unsigned ResultSymbol = None) const;

private:
    FunctionState &Function;
    InstructionTranslator &Translator;
    const Prototype &Proto;
    const ControlFlow &Flow;
    unsigned Depth = 0;

    std::optional<Calculation> ReadUntilTest(unsigned FirstNode, unsigned Limit, bool IsFirst);
    bool HasOnlyCalculations(unsigned FirstNode, unsigned EndNode) const;
};
}
