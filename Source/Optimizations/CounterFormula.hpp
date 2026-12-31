#pragma once

#include "CodeEditor.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Astra
{
struct FormulaStep
{
    Opcode Op;
    double Number;
};

struct CounterFormula
{
    std::vector<FormulaStep> Steps;
    bool IsSquare = false;

    bool IsText = false;
    std::string Prefix;
    std::string Suffix;
};

bool IsCounter(const std::vector<double> &Values);

struct CounterValue
{
    ConstantKind Kind = ConstantKind::Number;
    double Number = 0;
    std::string_view Text;
    const Constant *Source = nullptr;
};

class ChangingValue
{
public:
    ChangingValue(unsigned Offset, const std::vector<CounterValue> &Values);

    unsigned Offset;

    std::optional<std::vector<double>> PossibleCounter() const;
    std::optional<CounterFormula> FindFormula(const std::vector<double> &Counter) const;

private:
    bool AreNumbers = false;
    bool AreTexts = false;
    std::optional<std::vector<double>> Numbers;
    std::string Prefix;
    std::string Suffix;
};

void WriteFormula(Prototype &Proto, const CounterFormula &Formula, unsigned Counter, unsigned Target,
                  unsigned FreeRegister, std::vector<NewInstruction> &Out);
}
