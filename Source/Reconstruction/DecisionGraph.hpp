#pragma once

#include "AnalysisBudget.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Astra
{
struct DecisionResult
{
    std::string Text;
    bool HasCopies = false;
    bool HasChoice = false;
};

class DecisionGraph
{
public:
    static constexpr unsigned TestedValue = 0;

    explicit DecisionGraph(AnalysisBudget &Budget) : Budget(Budget), Nodes(1) {}

    unsigned AddTest(std::string Text, bool IsBoolean);
    unsigned AddValue(std::string Text);
    unsigned AddLiteral(const std::string &Text);
    void SetResults(unsigned Test, unsigned WhenTrue, unsigned WhenFalse);

    std::optional<DecisionResult> Write(unsigned First, std::size_t MaxLength);

private:
    struct Node
    {
        std::string Text;
        bool IsTest = false;
        bool IsTrueOrFalsy = false;
        bool IsFalseOrTruthy = false;
        bool IsLiteral = false;
        unsigned WhenTrue = TestedValue;
        unsigned WhenFalse = TestedValue;
        unsigned References = 0;
    };

    AnalysisBudget &Budget;
    std::vector<Node> Nodes;
    DecisionResult Result;

    void CountReferences(unsigned First);
    bool IsTestedValue(const Node &Test, unsigned Value, bool IsTrue) const;
    bool IsSameResult(const Node &First, const Node &Second, bool IsTrue) const;

    bool MergeNext(unsigned Current);
    void Merge(unsigned Current, unsigned Next, const char *Operator, bool IsInverted);

    bool CanWriteValue(const Node &Test, bool AllowCopies) const;
    void TurnIntoValue(unsigned Current);
    std::string ValueText(const Node &Test);
};
}
