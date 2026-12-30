#pragma once

#include "FunctionState.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Astra
{
class NameHints
{
public:
    explicit NameHints(FunctionState &Function) : Function(Function) {}

    std::string Get(unsigned SymbolId) const;
    void Set(unsigned SymbolId, std::string Hint);

    void NameUpvalue(const Instruction &Instr);
    void NameOperation(const Instruction &Instr);
    void NameMember(const Instruction &Instr, const std::string &FieldName);

    std::string NameCallResult(const Instruction &Call, const std::string &MethodName);

    void SetLastArgument(std::string Hint);

private:
    FunctionState &Function;
    std::unordered_map<unsigned, std::string> Hints;
    std::unordered_set<unsigned> Differences;
    std::string LastArgumentHint;

    void NameResult(const Instruction &Instr, const std::string &Name, bool MustKeep, bool IsAllowed);
    bool IsGuard(const Instruction &Instr) const;
    void NameSecondResult(const Instruction &Call);
    void NameNewObject(const Instruction &Call);
    std::string FindWellKnownName(const Instruction &Call, const std::string &MethodName) const;
    std::string FindGetterName(const Instruction &Call, const std::string &MethodName) const;
    std::string FindStringArgument(const Instruction &Call, unsigned Register) const;
};
}
