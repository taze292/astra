#pragma once

#include "FunctionState.hpp"

#include <string>
#include <vector>

namespace Astra
{
class FunctionDecompiler
{
public:
    FunctionDecompiler(ProgramState &Program, unsigned PrototypeId, std::vector<Upvalue> Upvalues, unsigned Depth);

    void NameFirstParameterSelf();
    void UseSelf(const std::string &Text);
    bool TakesRobloxObject() const;

    void SetInnermostClass(unsigned Id)
    {
        State.InnermostClass = Id;
    }

    std::string ParameterList() const;

    std::string WriteBody();

    unsigned ExportFrame() const
    {
        return State.ExportFrame;
    }

    bool IsInliningUndone() const
    {
        return State.IsInliningUndone;
    }

private:
    FunctionState State;

    StatementList BuildStatements();
    void CleanUp(StatementList &Statements);
};
}
