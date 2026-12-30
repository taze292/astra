#pragma once

#include "ClassMembers.hpp"
#include "FunctionState.hpp"

#include <string>
#include <vector>

namespace Astra
{
class ClassTranslator
{
public:
    explicit ClassTranslator(FunctionState &Function);

    void Start(const Instruction &Instr, StatementList &Out);
    void AddMethod(const Instruction &Closure, const std::string &Text);
    void FinishMethod(StatementList &Out);

    bool CreatesMethod(const Instruction &Closure) const;
    bool HasUnfinishedClass() const;

    const std::string &PrivateName(const Instruction &Access) const;

private:
    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;

    const Instruction *NewClass = nullptr;
    std::string Super;
    std::vector<ClassMethod> Methods;
    std::vector<std::string> MethodTexts;

    std::vector<PrivateNames> OuterClasses() const;
    void Finish(StatementList &Out);
    std::string FieldLines() const;
};
}
