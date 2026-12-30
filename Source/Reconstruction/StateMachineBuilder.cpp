#include "StateMachineBuilder.hpp"

#include "ExpressionText.hpp"
#include "InstructionTranslator.hpp"
#include "LoopAnalysis.hpp"
#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "SourceText.hpp"

namespace Astra
{
namespace
{
class StateMachineBuilder
{
public:
    explicit StateMachineBuilder(FunctionState &Function)
        : Function(Function), Program(Function.Program), Proto(Function.Proto), Translator(Function),
          NextPcSymbol(Program.AddSymbol("ProgramCounter", Function.Id, {.MustKeep = true})),
          NextPc(SymbolPlaceholder(NextPcSymbol))
    {
    }

    StatementList Build(const std::string &Reason)
    {
        StatementList Result;
        if (!Function.IsInliningUndone)
            AddRaw("-- Control flow required an explicit state machine. Function " + std::to_string(Function.Id) +
                       ": " + Reason,
                   Result);
        Result.push_back(MakeAssignment(NextPcSymbol, "0"));
        FindNativeLoops();
        AddIterators(Result);

        Statement Loop = MakeStatement(StatementKind::While, "true");
        Loop.Body = BuildStates(0, unsigned(Proto.Instructions.size()));
        AddRaw("error(\"Invalid decompiled control-flow state\")", Loop.Body);
        Result.push_back(std::move(Loop));
        return Result;
    }

private:
    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;
    InstructionTranslator Translator;
    const unsigned NextPcSymbol;
    const std::string NextPc;

    std::map<unsigned, unsigned> NativeLoops;
    std::map<unsigned, std::string> Iterators;

    // Small helpers

    static void AddRaw(std::string Text, StatementList &Out)
    {
        Out.push_back(MakeStatement(StatementKind::Raw, std::move(Text)));
    }

    void GoTo(int Pc, StatementList &Out) const
    {
        AddRaw(NextPc + " = " + std::to_string(Pc), Out);
    }

    void GoToEither(std::string Condition, int PcWhenTrue, int PcWhenFalse, StatementList &Out) const
    {
        Statement Choice = MakeStatement(StatementKind::If, std::move(Condition));
        GoTo(PcWhenTrue, Choice.Body);
        GoTo(PcWhenFalse, Choice.ElseBody);
        Out.push_back(std::move(Choice));
    }

    std::string Read(const Instruction &Instr, unsigned Offset) const
    {
        return Function.ReadText(Instr.A + Offset, Instr.Pc);
    }

    // Loops that stay loops

    void FindNativeLoops()
    {
        for (unsigned Head = 0; Head < Proto.Instructions.size(); ++Head)
        {
            const auto &Prepare = Proto.Instructions[Head];
            if (!IsGenericForPrepare(Prepare.Op))
                continue;
            unsigned Tail = Function.NodeAt(unsigned(Prepare.JumpTarget()));
            if (FindGenericLoopProblem(Function, Head, Tail, false).empty())
                NativeLoops[Head] = Tail;
        }
    }

    void AddIterators(StatementList &Out)
    {
        for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
        {
            const auto &Prepare = Proto.Instructions[Node];
            if (!IsGenericForPrepare(Prepare.Op) || NativeLoops.contains(Node) || Iterators.contains(Prepare.A))
                continue;
            std::string Iterator = SymbolPlaceholder(Program.AddSymbol("Iterator", Function.Id, {.MustKeep = true}));
            AddRaw("local " + Iterator, Out);
            Iterators[Prepare.A] = Iterator;
        }
        if (!Iterators.empty())
            Program.Output.Diagnostics.push_back(
                "Function " + std::to_string(Function.Id) +
                ": noncanonical generic iteration uses a coroutine helper; generalized iterator yields and "
                "coroutine identity may differ");
    }

    // The states

    StatementList BuildStates(unsigned Begin, unsigned End)
    {
        StatementList States;
        for (unsigned Node = Begin; Node < End; ++Node)
        {
            const auto &Instr = Proto.Instructions[Node];
            Statement State = MakeStatement(StatementKind::If, NextPc + " == " + std::to_string(Instr.Pc));
            auto Native = NativeLoops.find(Node);
            if (Native != NativeLoops.end() && Native->second < End)
            {
                BuildNativeLoop(Node, Native->second, State.Body);
                Node = Native->second;
            }
            else if (Instr.Op == Opcode::NewClass)
                Node = BuildClass(Node, State.Body);
            else
                BuildState(Node, State.Body);
            if (Instr.Op != Opcode::Return)
                State.Body.push_back(MakeStatement(StatementKind::Continue));
            States.push_back(std::move(State));
        }
        return States;
    }

    void BuildState(unsigned Node, StatementList &Out)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (IsConditionalJump(Instr.Op))
            GoToEither(Translator.ConditionText(Instr), Instr.JumpTarget(), int(Instr.NextPc), Out);
        else if (IsJump(Instr.Op) || Instr.Op == Opcode::ComparePrototype)
            GoTo(Instr.JumpTarget(), Out);
        else if (Instr.Op == Opcode::NumericForPrepare || Instr.Op == Opcode::NumericForLoop)
            BuildNumericFor(Instr, Out);
        else if (IsGenericForPrepare(Instr.Op))
            BuildGenericPrepare(Instr, Out);
        else if (Instr.Op == Opcode::GenericForLoop)
            BuildGenericNext(Instr, Out);
        else if (IsMethodLookup(Instr))
            BuildMethodCall(Node, Out);
        else
        {
            Translator.Translate(Instr, Out);
            bool AlsoJumps = Instr.Op == Opcode::LoadBoolean && Instr.C;
            if (Instr.Op != Opcode::Return)
                GoTo(AlsoJumps ? Instr.JumpTarget() : int(Instr.NextPc), Out);
        }
    }

    // Loops and calls inside of a state

    void BuildNumericFor(const Instruction &Instr, StatementList &Out)
    {
        const bool IsPrepare = Instr.Op == Opcode::NumericForPrepare;
        const std::string Limit = Read(Instr, 0);
        const std::string Step = Read(Instr, 1);
        const std::string Value = Read(Instr, 2);
        if (IsPrepare)
            for (const auto &Text : {Limit, Step, Value})
                AddRaw(Text + " = tonumber(" + Text + ")", Out);
        else
            AddRaw(Value + " = " + Value + " + " + Step, Out);

        const std::string Continues = "(" + Step + " > 0 and " + Value + " <= " + Limit + ") or (not (" + Step +
                                      " > 0) and " + Limit + " <= " + Value + ")";
        const int BodyPc = IsPrepare ? int(Instr.NextPc) : Instr.JumpTarget();
        const int EndPc = IsPrepare ? Instr.JumpTarget() : int(Instr.NextPc);
        GoToEither(Continues, BodyPc, EndPc, Out);
    }

    void BuildNativeLoop(unsigned Head, unsigned TailNode, StatementList &Out)
    {
        const auto &Prepare = Proto.Instructions[Head];
        const auto &Tail = Proto.Instructions[TailNode];
        const std::string TailPc = std::to_string(Tail.Pc);

        Statement Loop = MakeStatement(StatementKind::For);
        std::vector<std::string> Variables;
        for (unsigned Index = 0; Index < LoopVariableCount(Tail); ++Index)
        {
            Loop.Targets.push_back(
                Program.AddSymbol(LoopVariableName(Index), Function.Id, {.MustKeep = true, .IsParameter = true}));
            Variables.push_back(SymbolPlaceholder(Loop.Targets.back()));
            AddRaw(Read(Prepare, 3 + Index) + " = " + Variables.back(), Loop.Body);
        }
        Loop.Text = Join(Variables) + " in " + Join({Read(Prepare, 0), Read(Prepare, 1), Read(Prepare, 2)});
        GoTo(int(Prepare.NextPc), Loop.Body);

        Statement States = MakeStatement(StatementKind::While, NextPc + " >= " + std::to_string(Prepare.NextPc) +
                                                                   " and " + NextPc + " < " + TailPc);
        States.Body = BuildStates(Head + 1, TailNode);
        AddRaw("error(\"Invalid decompiled loop state\")", States.Body);
        Loop.Body.push_back(std::move(States));
        Statement Leave = MakeStatement(StatementKind::If, NextPc + " ~= " + TailPc);
        Leave.Body.push_back(MakeStatement(StatementKind::Break));
        Loop.Body.push_back(std::move(Leave));

        GoTo(int(Tail.Pc), Out);
        Out.push_back(std::move(Loop));
        Statement Finish = MakeStatement(StatementKind::If, NextPc + " == " + TailPc);
        GoTo(int(Tail.NextPc), Finish.Body);
        Out.push_back(std::move(Finish));
    }

    void BuildGenericPrepare(const Instruction &Prepare, StatementList &Out)
    {
        const auto &Tail = Proto.Instructions.at(Function.NodeAt(unsigned(Prepare.JumpTarget())));
        if (Tail.Op != Opcode::GenericForLoop)
            throw Error("Generic preparation does not target FORGLOOP");
        std::vector<std::string> Names;
        for (unsigned Index = 0; Index < LoopVariableCount(Tail); ++Index)
            Names.push_back("Item" + std::to_string(Index + 1));
        const std::string &Iterator = Iterators.at(Prepare.A);
        const std::string Values = Join({Read(Prepare, 0), Read(Prepare, 1), Read(Prepare, 2)});
        const std::string Start = Indentation(Function.Settings);

        Statement Choice = MakeStatement(StatementKind::If, "type(" + Read(Prepare, 0) + ") == \"function\"");
        AddRaw(Iterator + " = nil", Choice.Body);
        AddRaw(Iterator + " = coroutine.wrap(function()\n" + Start + "for " + Join(Names) + " in " + Values + " do\n" +
                   Start + Start + "coroutine.yield(true, " + Join(Names) + ")\n" + Start + "end\n" + Start +
                   "return false\n" + "end)",
               Choice.ElseBody);
        Out.push_back(std::move(Choice));
        GoTo(Prepare.JumpTarget(), Out);
    }

    void BuildGenericNext(const Instruction &Tail, StatementList &Out)
    {
        auto Found = Iterators.find(Tail.A);
        if (Found == Iterators.end())
            throw Error("Generic loop has no preparation");
        const std::string &Iterator = Found->second;
        const std::string HasNext = SymbolPlaceholder(Program.AddSymbol("HasNext", Function.Id, {.MustKeep = true}));
        std::vector<std::string> Variables;
        for (unsigned Index = 0; Index < LoopVariableCount(Tail); ++Index)
            Variables.push_back(Read(Tail, 3 + Index));

        AddRaw("local " + HasNext, Out);
        Statement Advance = MakeStatement(StatementKind::If, Iterator);
        AddRaw(HasNext + ", " + Join(Variables) + " = " + Iterator + "()", Advance.Body);
        AddRaw(Join(Variables) + " = " + Read(Tail, 0) + "(" + Read(Tail, 1) + ", " + Read(Tail, 2) + ")",
               Advance.ElseBody);
        AddRaw(HasNext + " = " + Read(Tail, 3) + " ~= nil", Advance.ElseBody);
        Out.push_back(std::move(Advance));
        AddRaw(Read(Tail, 2) + " = " + Read(Tail, 3), Out);
        GoToEither(HasNext, Tail.JumpTarget(), int(Tail.NextPc), Out);
    }

    unsigned BuildClass(unsigned Node, StatementList &Out)
    {
        Translator.Translate(Proto.Instructions[Node], Out);
        while (Translator.HasUnfinishedClass() && Node + 1 < Proto.Instructions.size())
            Translator.Translate(Proto.Instructions[++Node], Out);
        GoTo(int(Proto.Instructions[Node].NextPc), Out);
        return Node;
    }

    void BuildMethodCall(unsigned Node, StatementList &Out)
    {
        Translator.Translate(Proto.Instructions[Node], Out);
        while (++Node < Proto.Instructions.size())
        {
            const auto &Instr = Proto.Instructions[Node];
            if (IsConditionalJump(Instr.Op) || IsJump(Instr.Op) || Instr.Op == Opcode::Return)
                throw Error("NAMECALL is not paired with CALL");
            Translator.Translate(Instr, Out);
            if (IsCall(Instr.Op))
            {
                GoTo(int(Instr.NextPc), Out);
                return;
            }
        }
    }
};
}

StatementList BuildStateMachine(FunctionState &Function, const std::string &Reason)
{
    Function.UseStateMachine();
    return StateMachineBuilder(Function).Build(Reason);
}
}
