#pragma once

#include "Bytecode.hpp"
#include "Statement.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Astra
{
std::string Indentation(const Options &Settings, unsigned Level = 1);

std::string IndentLines(std::string Text, const Options &Settings);

std::string ConstantText(const Prototype &Proto, unsigned Index, const Options &Settings);

std::optional<std::string> LoadedLiteral(const Instruction &Instr, const Prototype &Proto, const Options &Settings);

std::string GlobalText(const Prototype &Proto, unsigned NameIndex);

std::string MemberText(const std::string &Object, const Prototype &Proto, unsigned NameIndex, const Options &Settings);

std::string ImportText(const Prototype &Proto, std::uint32_t Path, const Options &Settings);

std::vector<TableField> TemplateFields(const Prototype &Proto, unsigned TemplateIndex, const Options &Settings);

std::string TableText(const std::vector<TableField> &Fields, const Options &Settings);

std::string GcLocatorText(const Prototype &Proto, const Options &Settings);
}
