#include "RandomScript.hpp"

#include "CodeScrambler.hpp"

#include <algorithm>
#include <vector>

namespace Astra::Tests
{
namespace
{
class ScriptWriter
{
public:
    ScriptWriter(std::uint32_t Seed, const ScriptSettings &Settings)
        : Random(Seed), Settings(Settings), Remaining(Settings.Statements)
    {
    }

    std::string Write()
    {
        Line("local A, B, C = 3, \"text\", nil");
        Variables = {"A", "B", "C"};
        if (Settings.UsesObjects)
        {
            Line("local O = Object(\"O\")");
            Objects = {"O"};
        }
        while (Remaining > 0)
            WriteStatement(false);
        Line("return " + Value(1) + ", " + Value(1));
        return Text;
    }

private:
    RandomNumbers Random;
    const ScriptSettings &Settings;
    unsigned Remaining;
    unsigned Depth = 0;
    unsigned LastNumber = 0;
    unsigned FunctionDepth = 0;
    std::string Text;
    std::vector<std::string> Variables;
    std::vector<std::string> Constants;
    std::vector<std::string> Objects;
    std::vector<std::string> Functions;

    void Line(const std::string &Statement)
    {
        Text += std::string(Depth * 4, ' ') + Statement + '\n';
    }

    std::string NewName(const char *Start)
    {
        return Start + std::to_string(++LastNumber);
    }

    const std::string &Pick(const std::vector<std::string> &List)
    {
        return List[Random.Below(unsigned(List.size()))];
    }

    std::string Number()
    {
        return std::to_string(Random.Below(9));
    }

    // Values

    std::string Readable()
    {
        const auto Count = unsigned(Variables.size() + Constants.size());
        const unsigned Index = Random.Below(Count);
        return Index < Variables.size() ? Variables[Index] : Constants[Index - Variables.size()];
    }

    std::string Value(unsigned Level)
    {
        if (Level == 0 || Random.Chance(35))
            return Random.Chance(65) ? Readable() : Random.Chance(70) ? Number() : Random.Chance(50) ? "nil" : "false";
        switch (Random.Below(Settings.UsesObjects ? 12 : 7))
        {
        case 0:
            return "(tonumber(" + Readable() + ") or " + Number() + ") + " + Number();
        case 1:
            return "(" + Value(Level - 1) + ") and (" + Value(Level - 1) + ")";
        case 2:
            return "(" + Value(Level - 1) + ") or (" + Value(Level - 1) + ")";
        case 3:
            return "if " + Condition(Level - 1) + " then " + Value(Level - 1) + " else " + Value(Level - 1);
        case 4:
            return Condition(Level - 1);
        case 5:
            return "Values(" + Value(Level - 1) + ", " + Value(Level - 1) + ")";
        case 6:
            return "Global";
        case 7:
            return Pick(Objects) + "." + (Random.Chance(80) ? NameOfField() : "Missing");
        case 8:
            return Pick(Objects) + ":Method(" + Value(Level - 1) + ")";
        case 9:
            return Pick(Objects) + " + " + Number();
        case 10:
            return "#" + Pick(Objects);
        default:
            return Pick(Objects) + "[" + Number() + "]";
        }
    }

    std::string NameOfField()
    {
        return std::string("Field") + char('A' + Random.Below(3));
    }

    std::string Condition(unsigned Level)
    {
        switch (Random.Below(Level ? 9 : 6))
        {
        case 0:
        case 1:
        case 2:
            return "Choose(" + std::to_string(++LastNumber) + ")";
        case 3:
            return Readable() + (Random.Chance(50) ? " == " : " ~= ") +
                   (Random.Chance(40)   ? Number()
                    : Random.Chance(70) ? "nil"
                                        : "\"text\"");
        case 4:
            return Readable();
        case 5:
            return Settings.UsesObjects ? Pick(Objects) + " < " + Pick(Objects) : "not " + Readable();
        case 6:
            return "(" + Condition(Level - 1) + ") and (" + Condition(Level - 1) + ")";
        case 7:
            return "(" + Condition(Level - 1) + ") or (" + Condition(Level - 1) + ")";
        default:
            return "not (" + Condition(Level - 1) + ")";
        }
    }

    // Statements

    void WriteBlock(bool IsInLoop)
    {
        const std::size_t VariableCount = Variables.size();
        const std::size_t ConstantCount = Constants.size();
        const std::size_t FunctionCount = Functions.size();
        ++Depth;
        for (unsigned Count = 1 + Random.Below(4); Count > 0 && Remaining > 0; --Count)
            WriteStatement(IsInLoop);
        if (Random.Chance(18))
            Line(IsInLoop && Random.Chance(75) ? (Random.Chance(50) ? "break" : "continue")
                                               : "do return " + Value(1) + " end");
        --Depth;
        Variables.resize(VariableCount);
        Constants.resize(ConstantCount);
        Functions.resize(FunctionCount);
    }

    void Nest(const std::string &Start, bool IsInLoop, const std::string &End)
    {
        Line(Start);
        WriteBlock(IsInLoop);
        if (!End.empty())
            Line(End);
    }

    // Limits that need a conversion, raise an error, or are unknown

    std::string UnusualLimits()
    {
        switch (Random.Below(5))
        {
        case 0:
            return "1, \"3\"";
        case 1:
            return "\"2\", " + Number();
        case 2:
            return "1, " + Readable();
        case 3:
            return "Values(2), Values(" + Number() + ")";
        default:
            return "0.5, " + Number();
        }
    }

    void WriteStatement(bool IsInLoop)
    {
        Remaining -= Remaining > 0;
        const bool CanNest = Depth < Settings.MaxDepth;
        const unsigned Kind = Random.Below(CanNest ? 23 : 9);
        switch (Kind)
        {
        case 0:
        case 1:
            return Line("Log(" + Value(2) + ")");
        case 2:
        case 3:
            return Line(Pick(Variables) + " = " + Value(2));
        case 4:
        {
            const std::string Name = NewName("V");
            Line("local " + Name + " = " + Value(2));
            Variables.push_back(Name);
            return;
        }
        case 5:
            return Line(Random.Chance(50) ? "Global = " + Value(1) : "A = (tonumber(A) or 0) + 1");
        case 6:
            if (Settings.UsesObjects)
                return Line(Pick(Objects) + "." + NameOfField() + " = " + Value(1));
            return Line("Log(" + Readable() + ")");
        case 7:
            if (!Functions.empty())
                return Line((Random.Chance(50) ? Pick(Variables) + " = " : "") + Pick(Functions) + "(" + Value(1) +
                            ")");
            return Line("Log(" + Value(1) + ")");
        case 8:
            if (IsInLoop)
                return Line("if " + Condition(1) + " then " + (Random.Chance(50) ? "break" : "continue") + " end");
            return Line("if " + Condition(1) + " then return " + Value(1) + " end");
        case 9:
        case 10:
        case 11:
            return Nest("if " + Condition(2) + " then", IsInLoop, "end");
        case 12:
        case 13:
            Nest("if " + Condition(1) + " then", IsInLoop, "");
            if (Random.Chance(40))
                Nest("elseif " + Condition(1) + " then", IsInLoop, "");
            return Nest("else", IsInLoop, "end");
        case 14:
        case 15:
            return Nest("while " + Condition(1) + " do", true, "end");
        case 16:
            return Nest("repeat", true, "until not (" + Condition(1) + ")");
        case 17:
        case 18:
        {
            const std::string Name = NewName("I");
            const std::string Step = Random.Chance(70) ? "" : Random.Chance(50) ? ", 2" : ", -1";
            const std::string Limits = Random.Chance(80)
                                           ? (Step == ", -1" ? "4, 1" : "1, " + std::to_string(1 + Random.Below(4)))
                                           : UnusualLimits();
            Constants.push_back(Name);
            Nest("for " + Name + " = " + Limits + Step + " do", true, "end");
            Constants.pop_back();
            return;
        }
        case 19:
        case 20:
        {
            const std::string Key = NewName("K");
            const std::string Item = NewName("E");
            Constants.push_back(Key);
            Constants.push_back(Item);
            const std::string Lists[] = {"{ 5, 6, 7 }", "ipairs({ 4, 5 })", "pairs({ 8, 9 })", "Each(3)",
                                         "{}",          Readable()};
            Nest("for " + Key + ", " + Item + " in " + Lists[Random.Below(Random.Chance(85) ? 4 : 6)] + " do", true,
                 "end");
            Constants.pop_back();
            Constants.pop_back();
            return;
        }
        default:
            return WriteFunction();
        }
    }

    void WriteFunction()
    {
        if (!Settings.UsesFunctions || FunctionDepth > 2)
            return Line("Log(" + Value(1) + ")");
        const std::string Name = NewName("F");
        const std::string Parameter = NewName("P");
        if (Random.Chance(25))
        {
            ++FunctionDepth;
            Nest("Log(pcall(function()", false, "end))");
            --FunctionDepth;
            return;
        }
        Variables.push_back(Parameter);
        ++FunctionDepth;
        Nest("local function " + Name + "(" + Parameter + ", ...)", false, "end");
        --FunctionDepth;
        std::erase(Variables, Parameter);
        Functions.push_back(Name);
    }
};
}

std::string MakeRandomScript(std::uint32_t Seed, const ScriptSettings &Settings)
{
    return ScriptWriter(Seed, Settings).Write();
}
}
