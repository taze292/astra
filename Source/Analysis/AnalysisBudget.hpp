#pragma once

#include "Astra/Decompiler.hpp"

#include <cstddef>

namespace Astra
{
struct AnalysisBudget
{
    std::size_t Remaining;

    void Spend(std::size_t Amount = 1)
    {
        if (Amount > Remaining)
            throw Error("Analysis exceeds the work limit (max-analysis-work); large modules may need a higher "
                        "--max-analysis-work, up to 256000000");
        Remaining -= Amount;
    }
};
}
