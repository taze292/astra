#pragma once

#include "Bytecode.hpp"

#include <ranges>
#include <vector>

namespace Astra
{
using RegisterRange = std::ranges::iota_view<unsigned, unsigned>;

std::vector<unsigned> ReadRegisters(const Instruction &Instr, const Prototype &Proto);
RegisterRange WrittenRegisters(const Instruction &Instr, const Prototype &Proto);
}
