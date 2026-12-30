#pragma once

#include "FunctionState.hpp"

#include <set>
#include <vector>

namespace Astra
{
struct RepeatedCapture
{
    unsigned Node;
    unsigned Register;
    std::vector<unsigned> LoopStarts;
};

struct CaptureAnalysis
{
    std::set<unsigned> SharedRegisters;
    std::set<unsigned> BoxedRegisters;
    std::vector<RepeatedCapture> RepeatedCaptures;
};

CaptureAnalysis AnalyzeCaptures(const FunctionState &Function);

bool HasReusedCaptures(const FunctionState &Function);
}
