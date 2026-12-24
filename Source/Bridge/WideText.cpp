#include "WideText.hpp"

#include <windows.h>

namespace Astra
{
std::wstring ToWideText(const std::string &Text)
{
    int Length = MultiByteToWideChar(CP_UTF8, 0, Text.data(), int(Text.size()), nullptr, 0);
    std::wstring Wide(std::size_t(Length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, Text.data(), int(Text.size()), Wide.data(), Length);
    return Wide;
}
}
