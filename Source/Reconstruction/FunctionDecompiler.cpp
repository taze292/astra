#include "FunctionDecompiler.hpp"

#include "AssignmentGrouper.hpp"
#include "ExpressionText.hpp"
#include "FinalCleanup.hpp"
#include "FunctionWriter.hpp"
#include "GraphBuilder.hpp"
#include "LocalLimiter.hpp"
#include "LoopVariables.hpp"
#include "NameCollector.hpp"
#include "Placeholders.hpp"
#include "RegionBuilder.hpp"
#include "StateMachineBuilder.hpp"
#include "StatementCleanup.hpp"
#include "UnusedCode.hpp"

namespace Astra
{
namespace
{
void RemoveResultBase(StatementList &Statements, const std::string &Assignment)
{
    std::erase_if(Statements, [&](const Statement &Current)
                  { return Current.Kind == StatementKind::Raw && Current.Text.starts_with(Assignment); });
    for (auto &Current : Statements)
    {
        RemoveResultBase(Current.Body, Assignment);
        RemoveResultBase(Current.ElseBody, Assignment);
    }
}
}

FunctionDecompiler::FunctionDecompiler(ProgramState &Program, unsigned PrototypeId, std::vector<Upvalue> Upvalues,
                                       unsigned Depth)
    : State(Program, PrototypeId, std::move(Upvalues), Depth)
{
    Program.Evidence.AddParameters(PrototypeId, State.Parameters);
}

void FunctionDecompiler::NameFirstParameterSelf()
{
    auto &First = State.Program.Symbols[State.Parameters.front()];
    First.Name = "Self";
    First.OriginalName = "Self";
}

void FunctionDecompiler::UseSelf(const std::string &Text)
{
    if (!State.Parameters.empty())
        State.Program.UseSelf(State.Parameters.front(), Text);
}

bool FunctionDecompiler::TakesRobloxObject() const
{
    return State.Settings.Naming == VariableNaming::Inferred && IsRobloxObject(State, 0);
}

std::string FunctionDecompiler::ParameterList() const
{
    std::vector<std::string> Names;
    for (unsigned SymbolId : State.Parameters)
        Names.push_back(SymbolPlaceholder(SymbolId));
    if (State.Proto.IsVararg)
        Names.push_back("...");
    return "(" + Join(Names) + ")";
}

std::string FunctionDecompiler::WriteBody()
{
    StatementList Statements = BuildStatements();
    if (State.Settings.Naming == VariableNaming::Inferred)
        CollectNames(State);
    CleanUp(Statements);
    return WriteFunctionBody(State, Statements);
}

StatementList FunctionDecompiler::BuildStatements()
{
    const std::string FunctionName = "Function " + std::to_string(State.Id);
    std::string Reason = "requested by caller";
    if (!State.Settings.ForceStateMachine)
    {
        try
        {
            return RegionBuilder(State).Build();
        }
        catch (const StructureError &Problem)
        {
            Reason = Problem.what();
        }
        try
        {
            return BuildFromGraph(State);
        }
        catch (const StructureError &Problem)
        {
            Reason += "; " + std::string(Problem.what());
        }
    }
    if (!State.Settings.AllowFallback)
        throw Error(FunctionName + ": structuring failed (" + Reason + ")");
    State.Program.Output.Diagnostics.push_back(FunctionName + ": state machine (" + Reason + ")");
    ++State.Program.Output.StateMachineFunctions;
    State.StartAgain();
    return BuildStateMachine(State, Reason);
}

void FunctionDecompiler::CleanUp(StatementList &Statements)
{
    if (!State.NeedsResultBase)
        RemoveResultBase(Statements, SymbolPlaceholder(State.ResultBaseSymbol) + " = ");
    if (!State.UsesStateMachine)
        ReuseLoopVariables(State, Statements);
    for (unsigned Pass = 0; Pass < State.Settings.OptimizationPasses; ++Pass)
        if (!CleanUpStatements(State, Statements))
            break;
    const bool RemovesDeadCode = State.Settings.SimplifyControlFlow && State.Settings.OptimizationPasses > 0 &&
                                 !State.Settings.PreserveRegisters && !State.UsesStateMachine;
    if (RemovesDeadCode)
    {
        if (State.Proto.IsSimplified)
            ReturnValuesDirectly(State, Statements);
        if (RemoveDeadVariables(State, Statements))
            CleanUpStatements(State, Statements);
    }
    if (State.Settings.PreserveRegisters)
        GroupAssignments(State, Statements);
    else
    {
        if (UseCompoundAssignments(Statements))
            CleanUpStatements(State, Statements);
        RemoveEmptyStatements(State, Statements);
        CleanUpLoopEnds(Statements);
    }
    NameLoopVariables(State, Statements);
    NameModules(State, Statements);

    RemoveUnreachableCode(Statements);
    const bool HasTooManyLocals = HasManyLocals(State, Statements);
    if (HasTooManyLocals)
        RemoveUnusedAssignments(State, Statements);
    if (!Statements.empty() && Statements.back().Kind == StatementKind::Return && Statements.back().Text.empty())
        Statements.pop_back();
    if (!State.UsesStateMachine)
        MarkUnusedLoopVariables(State, Statements);
    if (HasTooManyLocals)
        LimitLocals(State, Statements);
}
}
