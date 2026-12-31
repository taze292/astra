#pragma once

#include "Bytecode.hpp"

namespace Astra
{
bool SimplifyControlFlow(Chunk &Parsed, std::size_t MaxWork);

bool RemoveUnreadCode(Chunk &Parsed, std::size_t MaxWork);
}
