#pragma once

#include "Astra/Decompiler.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace Astra
{
std::uint64_t MaxRequestSize(const Options &Settings);

std::string ReadRequestId(std::string_view Request);

bool HasRawBytecode(std::string_view Request);

std::string AnswerRequest(std::string_view Request, const Options &Settings);

std::string MakeErrorReply(const std::string &Id, std::string_view Message);
}
