#pragma once

#include "CodeEditor.hpp"

#include <optional>
#include <string>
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

std::optional<std::vector<double>> NumbersInTexts(const std::vector<std::string> &Texts);

std::optional<CounterFormula> FindFormula(const std::vector<Constant> &Values, const std::vector<double> &Counter);

void WriteFormula(Prototype &Proto, const CounterFormula &Formula, unsigned Counter, unsigned Target,
                  unsigned FreeRegister, std::vector<NewInstruction> &Out);
}
