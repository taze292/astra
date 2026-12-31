#include "Optimizations.hpp"

#include "InlinedCalls.hpp"
#include "UnrolledLoops.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned MaxPasses = 6;
constexpr unsigned MaxNestedLoops = 3;

FunctionLines FindFunctionLines(const Chunk &Parsed)
{
    FunctionLines Functions;
    Functions.MainPrototype = Parsed.MainPrototype;
    for (const auto &Proto : Parsed.Prototypes)
    {
        const unsigned Last = Proto.Lines.empty() ? 0 : std::ranges::max(Proto.Lines);
        Functions.Ranges.push_back({Proto.Line, std::max(Proto.Line, Last)});
    }
    return Functions;
}

bool RestoreLoops(Chunk &Parsed, const FunctionLines &Functions, AnalysisBudget &Budget)
{
    bool HasChanged = false;
    for (unsigned Prototype = 0; Prototype < Parsed.Prototypes.size(); ++Prototype)
        for (unsigned Pass = 0; Pass < MaxNestedLoops && RestoreUnrolledLoops(Parsed, Prototype, Functions, Budget);
             ++Pass)
            HasChanged = true;
    return HasChanged;
}
}

void UndoOptimizations(Chunk &Parsed, const Options &Settings)
{
    AnalysisBudget Budget{Settings.MaxAnalysisWork};
    const auto Functions = FindFunctionLines(Parsed);
    try
    {
        for (unsigned Pass = 0; Pass < MaxPasses; ++Pass)
        {
            const bool HasNewCalls = RestoreInlinedCalls(Parsed, Settings.MaxAnalysisCells, Budget);
            if (!RestoreLoops(Parsed, Functions, Budget) && !HasNewCalls)
                break;
        }
    }
    catch (const Error &)
    {
    }
}
}
