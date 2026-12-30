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

std::vector<LineRange> FindLineRanges(const Chunk &Parsed)
{
    std::vector<LineRange> Ranges;
    for (const auto &Proto : Parsed.Prototypes)
    {
        const unsigned Last = Proto.Lines.empty() ? 0 : std::ranges::max(Proto.Lines);
        Ranges.push_back({Proto.Line, std::max(Proto.Line, Last)});
    }
    return Ranges;
}

bool RestoreLoops(Chunk &Parsed, const std::vector<LineRange> &Ranges, AnalysisBudget &Budget)
{
    bool HasChanged = false;
    for (unsigned Prototype = 0; Prototype < Parsed.Prototypes.size(); ++Prototype)
    {
        const auto &Own = Ranges[Prototype];
        std::vector<LineRange> OtherFunctions;
        for (unsigned Other = 0; Other < Ranges.size(); ++Other)
        {
            const auto &Range = Ranges[Other];
            const bool IsAround = Range.First <= Own.First && Range.Last >= Own.Last;
            if (Other != Prototype && Other != Parsed.MainPrototype && !IsAround)
                OtherFunctions.push_back(Range);
        }
        auto &Proto = Parsed.Prototypes[Prototype];
        for (unsigned Pass = 0; Pass < MaxNestedLoops && RestoreUnrolledLoops(Proto, OtherFunctions, Budget); ++Pass)
            HasChanged = true;
    }
    return HasChanged;
}
}

void UndoOptimizations(Chunk &Parsed, const Options &Settings)
{
    AnalysisBudget Budget{Settings.MaxAnalysisWork};
    const auto Ranges = FindLineRanges(Parsed);
    try
    {
        for (unsigned Pass = 0; Pass < MaxPasses; ++Pass)
        {
            const bool HasNewCalls = RestoreInlinedCalls(Parsed, Settings.MaxAnalysisCells, Budget);
            if (!RestoreLoops(Parsed, Ranges, Budget) && !HasNewCalls)
                break;
        }
    }
    catch (const Error &)
    {
    }
}
}
