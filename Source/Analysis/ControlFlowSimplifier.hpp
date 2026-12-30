#pragma once

#include "Bytecode.hpp"

namespace Astra
{
bool SimplifyControlFlow(Chunk &Parsed, std::size_t MaxWork);
}
