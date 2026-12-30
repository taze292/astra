#include "FunctionWriter.hpp"

#include "Declarations.hpp"
#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "SourceText.hpp"
#include "StatementWriter.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr std::size_t DeclarationsPerLine = 8;

class FunctionWriter
{
public:
    FunctionWriter(FunctionState &Function, const StatementList &Statements)
        : Function(Function), Settings(Function.Settings), Statements(Statements), Indent(Function.Depth == 0 ? 0 : 1),
          LineStart(Indentation(Settings, Indent)), Declared(Function.Parameters.begin(), Function.Parameters.end())
    {
    }

    std::string Write()
    {
        Declarations Plan = PlanDeclarations(Function, Statements);
        WriteComments();
        const std::size_t CommentsEnd = Output.size();
        WriteDeclarations(Plan.AtTop);
        WriteBoxedParameters();
        WriteMultiValueVariables();
        WriteLocalsTable();

        const bool HasDeclarations = Output.size() > CommentsEnd;
        bool StartsWithLocal =
            !Statements.empty() && Statements[0].Kind == StatementKind::Assign && !IsFunctionValue(Statements[0].Text);
        if (!StartsWithLocal)
            AddBlankLines(Output, Settings);
        std::string Body = WriteStatements(Function, Plan, Statements, Declared, Indent);
        if (HasDeclarations && Body.starts_with(LineStart + "("))
            Body.insert(LineStart.size(), ";");
        return Output + Body;
    }

private:
    FunctionState &Function;
    const Options &Settings;
    const StatementList &Statements;
    const unsigned Indent;
    const std::string LineStart;
    std::set<unsigned> Declared;
    std::string Output;

    void WriteLine(const std::string &Text)
    {
        Output += LineStart + Text + "\n";
    }

    // Comments above a function

    void WriteComments()
    {
        if (Function.IsInliningUndone)
        {
            if (Function.Depth == 0)
                WriteLine("-- Uninlined by Astra");
            return;
        }
        if (!Settings.IncludeUpvalueComments || Function.Upvalues.empty())
            return;

        std::vector<std::string> Entries;
        const std::size_t UpvalueCount = Function.Upvalues.size() - Function.Proto.AddedUpvalues;
        for (std::size_t Index = 0; Index < UpvalueCount; ++Index)
            if (!IsOnlyForPrivateMembers(Index))
                Entries.push_back(DescribeUpvalue(Index));
        if (Entries.empty())
            return;
        if (Settings.CompactUpvalues)
            WriteLine("-- Upvalues: " + Join(Entries));
        else
        {
            const std::string EntryStart = Indentation(Settings);
            WriteLine("--[[");
            WriteLine(EntryStart + "Upvalues");
            for (const auto &Entry : Entries)
                WriteLine(EntryStart + Entry);
            WriteLine("]]--");
        }
        AddBlankLines(Output, Settings);
    }

    bool IsOnlyForPrivateMembers(std::size_t Upvalue) const
    {
        const auto &Code = Function.Proto.Instructions;
        return Function.Upvalues[Upvalue].Class != None &&
               std::none_of(Code.begin(), Code.end(), [&](const Instruction &Instr)
                            { return Instr.Op == Opcode::GetUpvalue && Instr.B == Upvalue; });
    }

    std::string DescribeUpvalue(std::size_t Index) const
    {
        const auto &Captured = Function.Upvalues[Index];
        const auto Symbols = FindSymbols(Captured.Value);
        std::string Text = Settings.IncludeUpvalueIndexes ? "[" + std::to_string(Index + 1) + "] " : "";
        Text += Symbols.empty() ? Captured.Name : SymbolPlaceholder(Symbols.front());
        return Text + (Captured.IsReference ? " (ref)" : " (copy)");
    }

    // Declarations at the start

    void WriteDeclarations(const std::set<unsigned> &Symbols)
    {
        std::vector<std::string> Names;
        for (unsigned SymbolId : Symbols)
        {
            if (Function.IsMultiValueSymbol(SymbolId))
                continue;
            if (Function.Program.Symbols[SymbolId].IsBoxed)
                WriteLine("local " + SymbolPlaceholder(SymbolId) + " = {}");
            else
                Names.push_back(SymbolPlaceholder(SymbolId));
            Declared.insert(SymbolId);
        }
        for (std::size_t Start = 0; Start < Names.size(); Start += DeclarationsPerLine)
        {
            auto First = Names.begin() + std::ptrdiff_t(Start);
            auto Last = Names.begin() + std::ptrdiff_t(std::min(Start + DeclarationsPerLine, Names.size()));
            WriteLine("local " + Join(std::vector<std::string>(First, Last)));
        }
    }

    void WriteBoxedParameters()
    {
        for (unsigned Register : Function.BoxedRegisters)
            if (Register < Function.Proto.ParameterCount)
            {
                const std::string Name = SymbolPlaceholder(Function.Registers[Register]);
                WriteLine(Name + " = { " + Name + " }");
            }
    }

    void WriteLocalsTable()
    {
        if (Function.LocalsTable == None)
            return;
        WriteLine("local " + SymbolPlaceholder(Function.LocalsTable) + " = {}");
        Declared.insert(Function.LocalsTable);
        Declared.insert(Function.TableLocals.begin(), Function.TableLocals.end());
    }

    void WriteMultiValueVariables()
    {
        if (Function.NeedsArguments)
        {
            if (!Function.Proto.IsVararg)
                throw Error("GETVARARGS in a non-variadic prototype");
            WriteLine("local " + SymbolPlaceholder(Function.ArgumentsSymbol) + " = table.pack(...)");
            Declared.insert(Function.ArgumentsSymbol);
        }
        if (!Function.NeedsResults)
            return;
        WriteLine("local " + SymbolPlaceholder(Function.ResultsSymbol) + " = { n = 0 }");
        Declared.insert(Function.ResultsSymbol);
        if (Function.NeedsResultBase)
            WriteLine("local " + SymbolPlaceholder(Function.ResultBaseSymbol) + " = 0");
        Declared.insert(Function.ResultBaseSymbol);
    }
};
}

std::string WriteFunctionBody(FunctionState &Function, const StatementList &Statements)
{
    return FunctionWriter(Function, Statements).Write();
}
}
