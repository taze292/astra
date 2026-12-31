#pragma once

#include "FunctionState.hpp"
#include "InstructionTranslator.hpp"
#include "ValueBuilder.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Astra
{
struct BranchTest
{
    std::string Text;
    int Target;
    unsigned Fallthrough;
    unsigned LastNode;
};

struct SeparatedTest
{
    unsigned FirstNode;
    unsigned TestNode;
    bool IsInverted;
};

class ConditionBuilder
{
public:
    ConditionBuilder(FunctionState &Function, InstructionTranslator &Translator, ValueBuilder &Values);

    BranchTest Build(unsigned Node, unsigned Limit);

    std::vector<SeparatedTest> FindSeparatedTests(const BranchTest &First, unsigned Limit) const;

private:
    struct Test
    {
        unsigned FirstNode;
        unsigned LastNode;
        unsigned WhenTrue;
        unsigned WhenFalse;
        std::string Text;
    };

    struct CompleteTests
    {
        std::size_t Count;
        unsigned Target;
        unsigned Fallthrough;
    };

    FunctionState &Function;
    InstructionTranslator &Translator;
    ValueBuilder &Values;
    const Prototype &Proto;
    const ControlFlow &Flow;

    std::optional<Test> ReadTest(unsigned Node, unsigned Limit, const std::vector<Test> &Earlier);
    unsigned FindLastTest(int Target) const;
    std::optional<SeparatedTest> FindSeparatedTest(unsigned FirstNode, int Target, unsigned Limit) const;
    std::optional<std::string> WriteTests(const std::vector<Test> &Tests, const CompleteTests &Complete) const;
};
}
