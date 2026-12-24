#include "SavedSettings.hpp"

#include <windows.h>

namespace Astra
{
namespace
{
constexpr const wchar_t *Folder = L"Software\\Astra";
constexpr const wchar_t *LowMemoryName = L"LowMemory";
}

bool LoadLowMemory()
{
    DWORD Value = 0;
    DWORD Size = sizeof(Value);
    RegGetValueW(HKEY_CURRENT_USER, Folder, LowMemoryName, RRF_RT_REG_DWORD, nullptr, &Value, &Size);
    return Value != 0;
}

void SaveLowMemory(bool IsWanted)
{
    const DWORD Value = IsWanted;
    RegSetKeyValueW(HKEY_CURRENT_USER, Folder, LowMemoryName, REG_DWORD, &Value, sizeof(Value));
}
}
