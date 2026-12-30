#pragma once

#include "Luau/Common.h"

#include <string_view>

namespace Astra::Tools
{
inline Luau::FValue<bool> *FindFlag(std::string_view Name)
{
    for (auto *Flag = Luau::FValue<bool>::list; Flag; Flag = Flag->next)
        if (Name == Flag->name)
            return Flag;
    return nullptr;
}

class FlagScope
{
public:
    FlagScope(Luau::FValue<bool> *Flag, bool Value) : Flag(Flag), OldValue(Flag && Flag->value)
    {
        if (Flag)
            Flag->value = Value;
    }

    ~FlagScope()
    {
        if (Flag)
            Flag->value = OldValue;
    }

    FlagScope(const FlagScope &) = delete;
    FlagScope &operator=(const FlagScope &) = delete;

private:
    Luau::FValue<bool> *Flag;
    bool OldValue;
};

class ClassFlags
{
public:
    static bool AreAvailable()
    {
        return FindFlag("DebugLuauUserDefinedClasses") != nullptr;
    }

private:
    FlagScope Classes{FindFlag("DebugLuauUserDefinedClasses"), true};
    FlagScope Runtime{FindFlag("DebugLuauUserDefinedClassesRuntime"), true};
    FlagScope Exports{FindFlag("LuauExportValueSyntax"), true};
};
}
