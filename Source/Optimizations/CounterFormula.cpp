#include "CounterFormula.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace Astra
{
namespace
{
bool IsSameNumber(double Left, double Right)
{
    return Left == Right && std::signbit(Left) == std::signbit(Right);
}

double RunStep(double Value, const FormulaStep &Step)
{
    switch (Step.Op)
    {
    case Opcode::AddConstant:
        return Value + Step.Number;
    case Opcode::SubtractConstant:
        return Value - Step.Number;
    case Opcode::MultiplyConstant:
        return Value * Step.Number;
    case Opcode::DivideConstant:
        return Value / Step.Number;
    default:
        return Step.Number - Value;
    }
}

bool Gives(std::initializer_list<FormulaStep> Steps, bool IsSquare, const std::vector<double> &Counter,
           const std::vector<double> &Wanted)
{
    for (std::size_t Round = 0; Round < Counter.size(); ++Round)
    {
        double Value = IsSquare ? Counter[Round] * Counter[Round] : Counter[Round];
        for (const auto &Step : Steps)
            Value = RunStep(Value, Step);
        if (!IsSameNumber(Value, Wanted[Round]))
            return false;
    }
    return true;
}

FormulaStep AddOffset(double Number)
{
    return Number < 0 ? FormulaStep{Opcode::SubtractConstant, -Number} : FormulaStep{Opcode::AddConstant, Number};
}

std::optional<CounterFormula> FindNumberFormula(const std::vector<double> &Counter, const std::vector<double> &Wanted)
{
    const double First = Counter[0];
    const double Factor = (Wanted[1] - Wanted[0]) / (Counter[1] - First);
    const double Rest = Wanted[0] - Factor * First;

    std::optional<CounterFormula> Found;
    auto Try = [&](std::initializer_list<FormulaStep> Steps, bool IsSquare = false)
    {
        if (!Found && Gives(Steps, IsSquare, Counter, Wanted))
            Found = {Steps, IsSquare, false, {}, {}};
    };
    Try({});
    Try({AddOffset(Wanted[0] - First)});
    Try({{Opcode::ConstantSubtract, Wanted[0] + First}});
    for (std::size_t Round = 0; Round < 2; ++Round)
        if (Counter[Round] != 0 && Wanted[Round] != 0)
        {
            Try({{Opcode::MultiplyConstant, Wanted[Round] / Counter[Round]}});
            Try({{Opcode::DivideConstant, std::round(Counter[Round] / Wanted[Round])}});
        }
    if (Factor != 0)
    {
        const double Shift = Rest / Factor;
        if (std::abs(Shift) == 1)
            Try({AddOffset(Shift), {Opcode::MultiplyConstant, Factor}});
        Try({{Opcode::MultiplyConstant, Factor}, AddOffset(Rest)});
        if (Factor < 0)
            Try({{Opcode::MultiplyConstant, -Factor}, {Opcode::ConstantSubtract, Rest}});
    }
    Try({}, true);
    return Found;
}

std::optional<double> ReadWholeNumber(std::string_view Text)
{
    if (Text.empty() || Text.size() > 9 || (Text.size() > 1 && Text.front() == '0') ||
        !std::ranges::all_of(Text, [](char Letter) { return Letter >= '0' && Letter <= '9'; }))
        return std::nullopt;
    unsigned Number = 0;
    for (const char Digit : Text)
        Number = Number * 10 + unsigned(Digit - '0');
    return Number;
}

struct TextParts
{
    std::size_t Prefix = 0;
    std::size_t Suffix = 0;
};

TextParts SharedParts(const std::vector<std::string_view> &Texts)
{
    TextParts Parts{Texts[0].size(), Texts[0].size()};
    for (const auto &Text : Texts)
    {
        const auto Start = std::ranges::mismatch(Texts[0], Text).in1 - Texts[0].begin();
        Parts.Prefix = std::min(Parts.Prefix, std::size_t(Start));
    }
    auto IsDigit = [&](std::size_t Index)
    {
        return Texts[0][Index] >= '0' && Texts[0][Index] <= '9';
    };
    while (Parts.Prefix > 0 && IsDigit(Parts.Prefix - 1))
        --Parts.Prefix;
    for (const auto &Text : Texts)
    {
        std::size_t Length = 0;
        while (Length < Text.size() - Parts.Prefix && Length < Texts[0].size() - Parts.Prefix &&
               Text[Text.size() - 1 - Length] == Texts[0][Texts[0].size() - 1 - Length])
            ++Length;
        Parts.Suffix = std::min(Parts.Suffix, Length);
    }
    while (Parts.Suffix > 0 && IsDigit(Texts[0].size() - Parts.Suffix))
        --Parts.Suffix;
    return Parts;
}
}

// Finding out how a value depends on the counter

bool IsCounter(const std::vector<double> &Values)
{
    constexpr double Limit = 1 << 30;
    const double Step = Values[1] - Values[0];
    if (Step == 0)
        return false;
    for (std::size_t Round = 0; Round < Values.size(); ++Round)
    {
        const double Value = Values[Round];
        if (Value != std::trunc(Value) || std::abs(Value) > Limit || (Value == 0 && std::signbit(Value)) ||
            Value != Values[0] + Step * double(Round))
            return false;
    }
    return true;
}

ChangingValue::ChangingValue(unsigned Offset, const std::vector<CounterValue> &Values) : Offset(Offset)
{
    auto HaveKind = [&](ConstantKind Kind)
    {
        return std::ranges::all_of(Values, [&](const CounterValue &Value) { return Value.Kind == Kind; });
    };
    AreNumbers = HaveKind(ConstantKind::Number);
    AreTexts = HaveKind(ConstantKind::String);

    std::vector<double> Found;
    Found.reserve(Values.size());
    if (Values[0].Kind != ConstantKind::String)
    {
        for (const auto &Value : Values)
            Found.push_back(Value.Number);
        Numbers = std::move(Found);
        return;
    }

    std::vector<std::string_view> Texts;
    Texts.reserve(Values.size());
    for (const auto &Value : Values)
        Texts.push_back(Value.Text);
    const TextParts Parts = SharedParts(Texts);
    for (const auto Text : Texts)
    {
        const auto Number = ReadWholeNumber(Text.substr(Parts.Prefix, Text.size() - Parts.Prefix - Parts.Suffix));
        if (!Number)
            return;
        Found.push_back(*Number);
    }
    Numbers = std::move(Found);
    Prefix = Texts[0].substr(0, Parts.Prefix);
    Suffix = Texts[0].substr(Texts[0].size() - Parts.Suffix);
}

std::optional<std::vector<double>> ChangingValue::PossibleCounter() const
{
    return Numbers && IsCounter(*Numbers) ? Numbers : std::nullopt;
}

std::optional<CounterFormula> ChangingValue::FindFormula(const std::vector<double> &Counter) const
{
    if (AreNumbers)
        return FindNumberFormula(Counter, *Numbers);
    if (!AreTexts || Numbers != Counter)
        return std::nullopt;
    return CounterFormula{{}, false, true, Prefix, Suffix};
}

// Writing the calculation

void WriteFormula(Prototype &Proto, const CounterFormula &Formula, unsigned Counter, unsigned Target,
                  unsigned FreeRegister, std::vector<NewInstruction> &Out)
{
    auto Add = [&](Instruction Instr)
    {
        Out.push_back({std::move(Instr)});
    };
    if (Formula.IsText)
    {
        unsigned Last = FreeRegister;
        if (!Formula.Prefix.empty())
            Add(LoadValue(Proto, Last++, MakeText(Formula.Prefix)));
        Add(MakeInstruction(Opcode::Move, Last, Counter));
        if (!Formula.Suffix.empty() || Formula.Prefix.empty())
            Add(LoadValue(Proto, ++Last, MakeText(Formula.Suffix)));
        Add(MakeInstruction(Opcode::Concat, Target, FreeRegister, Last));
        return;
    }

    unsigned Source = Counter;
    if (Formula.IsSquare)
    {
        Add(MakeInstruction(Opcode::Multiply, Target, Counter, Counter));
        Source = Target;
    }
    for (const auto &Step : Formula.Steps)
    {
        const unsigned Index = AddConstant(Proto, MakeNumber(Step.Number));
        if (Step.Op == Opcode::ConstantSubtract)
            Add(MakeInstruction(Step.Op, Target, Index, Source));
        else
            Add(MakeInstruction(Step.Op, Target, Source, Index));
        Source = Target;
    }
    if (Source == Counter)
        Add(MakeInstruction(Opcode::Move, Target, Counter));
}
}
