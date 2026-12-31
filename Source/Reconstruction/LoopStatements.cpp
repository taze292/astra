#include "LoopStatements.hpp"

#include "ExpressionText.hpp"
#include "LoopAnalysis.hpp"
#include "Placeholders.hpp"
#include "SourceText.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
std::string ReadText(const FunctionState &Function, const Instruction &Instr, unsigned Offset)
{
    return Function.ReadText(Instr.A + Offset, Instr.Pc);
}

std::string NumericCondition(const std::string &Limit, const std::string &Step, const std::string &Value,
                             const LoopNumbers &Known)
{
    if (Known.Step > 0)
        return Value + " <= " + Limit;
    if (Known.Step < 0)
        return Value + " >= " + Limit;
    return "(" + Step + " > 0 and " + Value + " <= " + Limit + ") or (not (" + Step + " > 0) and " + Limit +
           " <= " + Value + ")";
}

Statement AssignRegisters(const FunctionState &Function, const Instruction &Instr, unsigned First, unsigned Count,
                          std::string Value)
{
    std::vector<unsigned> Targets;
    std::vector<std::string> Texts;
    bool HasBox = false;
    for (unsigned Register = First; Register < First + Count; ++Register)
    {
        Targets.push_back(Function.WrittenSymbol(Register, Instr.Pc));
        Texts.push_back(Function.SymbolText(Targets.back()));
        HasBox |= Function.Program.Symbols[Targets.back()].IsBoxed;
    }
    if (HasBox)
        return MakeStatement(StatementKind::Raw, Join(Texts) + " = " + Value);
    Statement Assignment = MakeStatement(StatementKind::Assign, std::move(Value));
    Assignment.Targets = std::move(Targets);
    Assignment.IsCall = true;
    return Assignment;
}
}

// Loops that stay loops

Statement MakeNumericLoop(FunctionState &Function, const Instruction &Prepare, unsigned BodyPc)
{
    const unsigned Counter = Function.Program.AddSymbol("Index", Function.Id, {.MustKeep = true, .IsParameter = true});
    const std::string CounterText = SymbolPlaceholder(Counter);
    Statement Loop = MakeStatement(
        StatementKind::For,
        CounterText + " = " +
            Join({ReadText(Function, Prepare, 2), ReadText(Function, Prepare, 0), ReadText(Function, Prepare, 1)}));
    Loop.Targets = {Counter};
    Loop.OuterVariables = Function.OuterVariablesOf(BodyPc);
    Loop.Body.push_back(Function.AssignRegister(Prepare.A + 2, Prepare.Pc, CounterText, true));
    Function.Program.Evidence.AddCopy(Function.WrittenSymbol(Prepare.A + 2, Prepare.Pc), Counter);
    return Loop;
}

Statement MakeGenericLoop(FunctionState &Function, const Instruction &Prepare, const Instruction &Tail, unsigned BodyPc)
{
    ProgramState &Program = Function.Program;
    Statement Loop = MakeStatement(StatementKind::For);
    Loop.OuterVariables = Function.OuterVariablesOf(BodyPc);
    std::vector<std::string> Variables;
    for (unsigned Index = 0; Index < LoopVariableCount(Tail); ++Index)
    {
        unsigned Register = Prepare.A + 3 + Index;
        unsigned Known = Function.WrittenSymbol(Register, Tail.Pc);
        bool IsUsed = std::find(Loop.Targets.begin(), Loop.Targets.end(), Known) != Loop.Targets.end();
        if (Program.Symbols[Known].IsDebugName && Function.IsStable(Known) && Known != Function.Registers[Register] &&
            !IsUsed)
        {
            Program.Symbols[Known].IsParameter = true;
            Program.Symbols[Known].MustKeep = true;
            Function.LoopVariables.push_back(Known);
            Loop.Targets.push_back(Known);
        }
        else
        {
            Loop.Targets.push_back(
                Program.AddSymbol(LoopVariableName(Index), Function.Id, {.MustKeep = true, .IsParameter = true}));
            Loop.Body.push_back(
                Function.AssignRegister(Register, Tail.Pc, SymbolPlaceholder(Loop.Targets.back()), true));
            Program.Evidence.AddCopy(Known, Loop.Targets.back());
        }
        Variables.push_back(SymbolPlaceholder(Loop.Targets.back()));
    }
    Loop.Text = Join(Variables) + " in " +
                Join({ReadText(Function, Prepare, 0), ReadText(Function, Prepare, 1), ReadText(Function, Prepare, 2)});
    return Loop;
}

// Loops that other code jumps into

// A loop that stops at once raises the same errors as the original one

void AddLoopCheck(FunctionState &Function, const std::string &Values, const char *Separator, StatementList &Out)
{
    const unsigned Unused = Function.Program.AddSymbol("_", Function.Id, {.MustKeep = true, .IsParameter = true});
    Statement Check = MakeStatement(StatementKind::For, SymbolPlaceholder(Unused) + Separator + Values);
    Check.Targets = {Unused};
    Check.Body.push_back(MakeStatement(StatementKind::Break));
    Out.push_back(std::move(Check));
}

std::string StartNumericLoop(FunctionState &Function, const Instruction &Prepare, const LoopNumbers &Known,
                             StatementList &Out)
{
    if (!Known.AreNumbers)
    {
        AddLoopCheck(Function,
                     Join({ReadText(Function, Prepare, 2), ReadText(Function, Prepare, 0), ReadText(Function, Prepare, 1)}),
                     " = ", Out);
        for (unsigned Offset = 0; Offset < 3; ++Offset)
            Out.push_back(Function.AssignRegister(Prepare.A + Offset, Prepare.Pc,
                                                  "tonumber(" + ReadText(Function, Prepare, Offset) + ")"));
    }
    else if (Function.ReadSymbol(Prepare.A + 2, Prepare.Pc) != Function.WrittenSymbol(Prepare.A + 2, Prepare.Pc))
        Out.push_back(Function.AssignRegister(Prepare.A + 2, Prepare.Pc, ReadText(Function, Prepare, 2), true));
    return NumericCondition(ReadText(Function, Prepare, 0), ReadText(Function, Prepare, 1),
                            Function.SymbolText(Function.WrittenSymbol(Prepare.A + 2, Prepare.Pc)), Known);
}

std::string ContinueNumericLoop(const FunctionState &Function, const Instruction &Tail, const LoopNumbers &Known,
                                StatementList &Out)
{
    const std::string Step = ReadText(Function, Tail, 1);
    Out.push_back(Function.AssignRegister(Tail.A + 2, Tail.Pc, "(" + ReadText(Function, Tail, 2) + " + " + Step + ")"));
    return NumericCondition(ReadText(Function, Tail, 0), Step,
                            Function.SymbolText(Function.WrittenSymbol(Tail.A + 2, Tail.Pc)), Known);
}

void StartGenericLoop(FunctionState &Function, const Instruction &Prepare, unsigned VariableCount, StatementList &Out)
{
    const std::string Values = ReadText(Function, Prepare, 0);
    if (Prepare.Op != Opcode::GenericForPrepare)
    {
        Statement IsWrong = MakeStatement(StatementKind::If, "type(" + Values + ") ~= \"function\"");
        AddLoopCheck(Function, Values, " in ", IsWrong.Body);
        Out.push_back(std::move(IsWrong));
        return;
    }
    std::vector<std::string> Names;
    for (unsigned Index = 0; Index < VariableCount; ++Index)
        Names.push_back("Item" + std::to_string(Index + 1));

    Statement IsNoTable = MakeStatement(StatementKind::If, "type(" + Values + ") ~= \"table\"");
    AddLoopCheck(Function, Values, " in ", IsNoTable.Body);
    const auto SetState = [&](const std::string &State)
    {
        return StatementList{AssignRegisters(Function, Prepare, Prepare.A, 3, State)};
    };
    const std::string Start = Indentation(Function.Settings);
    const std::string Iterator = "coroutine.wrap(function(Values)\n" + Start + "for " + Join(Names) +
                                 " in Values do\n" + Start + Start + "coroutine.yield(" + Join(Names) + ")\n" + Start +
                                 "end\nend)";
    const unsigned MetatableSymbol = Function.Program.AddSymbol("Metatable", Function.Id, {.MustKeep = true});
    const std::string Metatable = SymbolPlaceholder(MetatableSymbol);

    Statement IsNotCallable = MakeStatement(StatementKind::If, "not rawget(" + Metatable + ", \"__call\")");
    IsNotCallable.Body.push_back(IsNoTable);
    IsNotCallable.Body.push_back(SetState("next, " + Values + ", nil").front());
    Statement HasIterator = MakeStatement(StatementKind::If, "rawget(" + Metatable + ", \"__iter\")");
    HasIterator.Body = SetState("rawget(" + Metatable + ", \"__iter\")(" + Values + ")");
    HasIterator.ElseBody.push_back(std::move(IsNotCallable));
    Statement IsLocked = MakeStatement(StatementKind::If, "type(" + Metatable + ") ~= \"table\"");
    IsLocked.Body = SetState(Iterator + ", " + Values + ", nil");
    IsLocked.ElseBody.push_back(std::move(HasIterator));
    Statement IsPlain = MakeStatement(StatementKind::If, Metatable + " == nil");
    IsPlain.Body.push_back(std::move(IsNoTable));
    IsPlain.Body.push_back(SetState("next, " + Values + ", nil").front());
    IsPlain.ElseBody.push_back(std::move(IsLocked));

    Statement IsNoFunction = MakeStatement(StatementKind::If, "type(" + Values + ") ~= \"function\"");
    IsNoFunction.Body.push_back(MakeAssignment(MetatableSymbol, "getmetatable(" + Values + ")"));
    IsNoFunction.Body.push_back(std::move(IsPlain));
    Out.push_back(std::move(IsNoFunction));
}

std::string ContinueGenericLoop(const FunctionState &Function, const Instruction &Tail, StatementList &Out)
{
    const std::string Call =
        ReadText(Function, Tail, 0) + "(" + ReadText(Function, Tail, 1) + ", " + ReadText(Function, Tail, 2) + ")";
    Out.push_back(AssignRegisters(Function, Tail, Tail.A + 3, LoopVariableCount(Tail), Call));
    const std::string First = Function.SymbolText(Function.WrittenSymbol(Tail.A + 3, Tail.Pc));
    Out.push_back(Function.AssignRegister(Tail.A + 2, Tail.Pc, First, true));
    return First + " ~= nil";
}
}
