#pragma once

#include "FunctionState.hpp"

namespace Astra
{
bool IsRobloxObject(const FunctionState &Function, unsigned Parameter);

void CollectNames(FunctionState &Function);
}
