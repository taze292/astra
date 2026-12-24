#pragma once

#include "FunctionState.hpp"

#include <map>
#include <string>

namespace Astra
{
class NameHints
{
public:
    explicit NameHints(FunctionState &Function) : Function(Function) {}

    std::string Get(unsigned SymbolId) const;
    void Set(unsigned SymbolId, std::string Hint);

    void NameMember(const Instruction &Instr, const std::string &FieldName);

    std::string NameCallResult(const Instruction &Call, const std::string &MethodName);

    void SetLastArgument(std::string Hint);

private:
    FunctionState &Function;
    std::map<unsigned, std::string> Hints;
    std::string LastArgumentHint;

    void NameResult(const Instruction &Instr, const std::string &Name, bool MustKeep, bool IsAllowed);
    void NameSecondResult(const Instruction &Call);
    void NameNewObject(const Instruction &Call);
    std::string FindWellKnownName(const Instruction &Call, const std::string &MethodName) const;
    std::string FindGetterName(const Instruction &Call, const std::string &MethodName) const;
    std::string FindStringArgument(const Instruction &Call, unsigned Register) const;
};
}
