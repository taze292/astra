#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace Astra
{
using NameList = std::span<const std::string_view>;

NameList EventParameters(std::string_view Event);
NameList CallbackFieldParameters(std::string_view Field);

struct CallbackArgument
{
    unsigned Position = 0;
    NameList Parameters;
};

CallbackArgument FindCallbackArgument(std::string_view Function, bool IsMethod);

struct RobloxType
{
    std::string_view Name;
    unsigned Score = 0;
};

using MemberTest = std::function<bool(std::string_view)>;
RobloxType FindTypeByMembers(const MemberTest &HasMember);

inline constexpr unsigned LikelyType = 2;
inline constexpr unsigned CertainType = 3;

bool IsNameOfType(std::string_view Name);
bool IsVagueName(std::string_view Name);
bool IsRelationName(std::string_view Name);
bool IsCommonProperty(std::string_view Name);
bool IsClock(std::string_view Function);
bool TakesStoreKey(std::string_view Method);
}
