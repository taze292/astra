#pragma once

#include "Bytecode.hpp"

#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Astra
{
class MatchValues
{
public:
    static constexpr int Unknown = -1;

    static int AtStart(unsigned Register)
    {
        return int(Register);
    }

    static int Parameter(unsigned Index)
    {
        return FirstParameter + int(Index);
    }

    static bool IsAtStart(int Value)
    {
        return Value >= 0 && Value < FirstParameter;
    }

    static bool IsParameter(int Value)
    {
        return Value >= FirstParameter && Value < FirstOther;
    }

    static unsigned IndexOf(int Value)
    {
        return unsigned(Value % FirstParameter);
    }

    struct Term
    {
        Opcode Op = Opcode::Nop;
        int Left = Unknown;
        int Right = Unknown;
    };

    int New();
    int FromConstant(const Constant &Value);
    int FromTerm(Opcode Op, int Left, int Right);

    const Constant *ConstantOf(int Value) const;
    const Term *TermOf(int Value) const;

private:
    static constexpr int FirstParameter = 256;
    static constexpr int FirstOther = 512;

    int Next = FirstOther;
    std::unordered_map<std::string, int> KnownConstants;
    std::unordered_map<int, Constant> Constants;
    std::map<std::tuple<Opcode, int, int>, int> KnownTerms;
    std::unordered_map<int, Term> Terms;
};

std::string ConstantKey(const Constant &Value);
bool IsTruthy(const Constant &Value);

std::optional<Constant> Calculate(Opcode Op, const std::vector<const Constant *> &Inputs);
std::optional<bool> CompareConstants(Opcode Op, const Constant &Left, const Constant &Right);
}
