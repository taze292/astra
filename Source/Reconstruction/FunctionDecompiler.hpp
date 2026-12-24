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
