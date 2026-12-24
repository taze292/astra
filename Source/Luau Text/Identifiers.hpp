#pragma once

#include "Astra/Decompiler.hpp"

#include <string>
#include <string_view>

namespace Astra
{
bool IsLetterOrDigit(char Character);
bool IsDigit(char Character);

bool IsNameCharacter(char Character);

bool IsKeyword(std::string_view Text);

bool IsIdentifier(std::string_view Text);

bool IsNumberedName(std::string_view Text, std::string_view Prefix);

std::string ToPascalCase(std::string_view Text);

std::string ToCase(std::string_view Text, VariableCase Casing);
}
