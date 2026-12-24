#pragma once

#include <string>
#include <string_view>

namespace Astra::Parity
{
bool HasComment(std::string_view Source);

std::string RemoveLayout(std::string_view Source);
}
