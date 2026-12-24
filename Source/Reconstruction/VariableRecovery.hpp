#pragma once

#include "CaptureAnalysis.hpp"
#include "FunctionState.hpp"

#include <vector>

namespace Astra
{
void RecoverVariables(FunctionState &Function, const std::vector<RepeatedCapture> &RepeatedCaptures);
}
