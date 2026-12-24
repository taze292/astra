#pragma once

#include "FunctionState.hpp"

#include <string>
#include <vector>

namespace Astra
{
class OpenValues
{
public:
    explicit OpenValues(FunctionState &Function);

    bool TryKeep(const Instruction &Producer, const std::string &Expression);

    bool HasExpression() const
    {
        return !Expression.empty();
    }

    void Forget()
    {
        Expression.clear();
    }

    void Store(const Instruction &Producer, const std::string &Packed, StatementList &Out);

    std::vector<std::string> Take(const Instruction &Consumer, unsigned First, const char *TableName,
                                  StatementList &Out);

    void TakeForList(const Instruction &Consumer, StatementList &Out);

private:
    FunctionState &Function;
    const Prototype &Proto;
    std::string Expression;
    unsigned ExpressionRegister = 0;

    bool CanKeep(const Instruction &Producer) const;
    bool AreStable(unsigned First, unsigned End, unsigned Pc) const;
    int FindStoredRegister(unsigned Pc) const;
    std::string ItemText(unsigned Table, const std::string &Index) const;
};

Statement MakeListItem(const std::string &Table, unsigned Index, const std::string &Value);
}
