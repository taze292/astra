#pragma once

#include <string>

namespace Astra::Tests
{
struct BehaviorTrace
{
    std::string Events;
    bool IsStopped = false;

    bool IsSameAs(const BehaviorTrace &Other) const;
};

// Runs a script and writes down everything that other code can notice: calls, metamethods, results, and errors.
// It is stopped after MaxSteps instructions.
BehaviorTrace TraceBehavior(const std::string &Bytecode, unsigned MaxSteps = 100000);
}
