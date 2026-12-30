#include "FunctionState.hpp"

#include "CaptureAnalysis.hpp"
#include "Literals.hpp"
#include "Placeholders.hpp"
#include "SourceText.hpp"
#include "TypeNames.hpp"
#include "VariableRecovery.hpp"

#include <algorithm>

namespace Astra
{
// Creating the variables

FunctionState::FunctionState(ProgramState &Program, unsigned PrototypeId, std::vector<Upvalue> Captured, unsigned Depth)
    : Program(Program), Settings(Program.Settings), Proto(Program.Bytecode.Prototypes.at(PrototypeId)), Id(PrototypeId),
      Depth(Depth), Flow(Proto, Settings.MaxAnalysisCells, Program.Budget), Upvalues(std::move(Captured))
{
    if (Depth > Settings.MaxNesting)
        throw Error("Function nesting exceeds configured limit");
    if (Upvalues.size() < Proto.UpvalueCount)
        throw Error("Main prototype has unbound upvalues");

    IsInliningUndone = std::any_of(Proto.Instructions.begin(), Proto.Instructions.end(),
                                   [](const Instruction &Instr) { return Instr.Op == Opcode::ComparePrototype; });

    CaptureAnalysis Captures = AnalyzeCaptures(*this);
    SharedRegisters = Captures.SharedRegisters;
    BoxedRegisters = Captures.BoxedRegisters;
    AddSymbols();
    RecoverVariables(*this, Captures.RepeatedCaptures);
    LimitBoxes();
    if (HasReusedCaptures(*this))
        UseSafeCaptures();
    if (Settings.UseTypeNames)
        FindTypeNames(*this);
    if (Program.ShouldFindExports())
        AddToExports();
}

void FunctionState::AddSymbols()
{
    for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
    {
        bool IsParameter = Register < Proto.ParameterCount;
        SymbolTraits Traits;
        Traits.MustKeep = IsParameter;
        Traits.IsParameter = IsParameter;
        Traits.IsBoxed = BoxedRegisters.contains(Register);

        std::string Name = (IsParameter ? "Argument" : "Value") + std::to_string(Register + 1);
        for (const auto &Local : Proto.Locals)
        {
            bool IsWholeFunction = (IsParameter && Local.StartPc <= 1) || Traits.IsBoxed;
            if (Local.Register != Register || !IsWholeFunction)
                continue;
            Name = Local.Name;
            Traits.IsDebugName = true;
            break;
        }

        Registers.push_back(Program.AddSymbol(Name, Id, Traits));
        if (IsParameter)
            Parameters.push_back(Registers.back());
    }

    for (const auto &Local : Proto.Locals)
    {
        bool IsParameter = Local.StartPc <= 1 && Local.Register < Proto.ParameterCount;
        if (IsParameter)
            LocalSymbols.push_back(Registers[Local.Register]);
        else
            LocalSymbols.push_back(Program.AddSymbol(Local.Name, Id, {.MustKeep = true, .IsDebugName = true}));
    }

    ResultsSymbol = Program.AddSymbol("Results", Id, {.MustKeep = true});
    Program.Symbols[ResultsSymbol].IsShared = true;
    ResultBaseSymbol = Program.AddSymbol("ResultBase", Id, {.MustKeep = true});
    ArgumentsSymbol = Program.AddSymbol("Arguments", Id, {.MustKeep = true});
}

void FunctionState::AddToExports()
{
    std::vector<unsigned> UpvalueSymbols;
    for (const auto &Captured : Upvalues)
    {
        auto Symbols = FindSymbols(Captured.Value);
        bool HasOneValue = !Captured.IsReference && Symbols.size() == 1;
        UpvalueSymbols.push_back(HasOneValue ? Symbols.front() : None);
    }
    ExportFrame = Program.Exports.AddFunction(Proto, Id, Flow, ReadSymbols, WriteSymbols, UpvalueSymbols, Parameters);
    if (Depth == 0)
        Program.MainExportFrame = ExportFrame;
}

// Reading and writing variables

unsigned FunctionState::NodeAt(unsigned Pc) const
{
    if (Pc == Proto.Code.size())
        return unsigned(Proto.Instructions.size());
    int Node = Proto.InstructionAt(Pc);
    if (Node < 0)
        throw StructureError("invalid region boundary");
    return unsigned(Node);
}

unsigned FunctionState::PcOf(unsigned Node) const
{
    return Node == Proto.Instructions.size() ? unsigned(Proto.Code.size()) : Proto.Instructions[Node].Pc;
}

unsigned FunctionState::SymbolAt(const RegisterTable &Symbols, unsigned Register, unsigned Pc) const
{
    if (Register >= Proto.StackSize)
        throw Error("Invalid register during reconstruction");
    if (UsesStateMachine)
        return Registers[Register];
    return Symbols.At(NodeAt(Pc), Register);
}

unsigned FunctionState::ReadSymbol(unsigned Register, unsigned Pc) const
{
    return SymbolAt(ReadSymbols, Register, Pc);
}

unsigned FunctionState::WrittenSymbol(unsigned Register, unsigned Pc) const
{
    return SymbolAt(WriteSymbols, Register, Pc);
}

std::string FunctionState::ReadText(unsigned Register, unsigned Pc) const
{
    return SymbolText(ReadSymbol(Register, Pc));
}

std::string FunctionState::SymbolText(unsigned SymbolId) const
{
    return SymbolPlaceholder(SymbolId) + (Program.Symbols[SymbolId].IsBoxed ? "[1]" : "");
}

Statement FunctionState::AssignRegister(unsigned Register, unsigned Pc, std::string Value, bool IsPure,
                                        bool IsCall) const
{
    unsigned Target = WrittenSymbol(Register, Pc);
    if (Program.Symbols[Target].IsBoxed)
        return MakeStatement(StatementKind::Raw, SymbolText(Target) + " = " + Value);
    return MakeAssignment(Target, std::move(Value), IsPure, IsCall);
}

// Questions about variables

bool FunctionState::IsStable(unsigned SymbolId) const
{
    const auto &Variable = Program.Symbols[SymbolId];
    return !Variable.IsBoxed && !Variable.IsShared;
}

bool FunctionState::IsSharedOrBoxed(unsigned Register) const
{
    return BoxedRegisters.contains(Register) || SharedRegisters.contains(Register);
}

bool FunctionState::IsMultiValueSymbol(unsigned SymbolId) const
{
    return SymbolId == ResultsSymbol || SymbolId == ResultBaseSymbol || SymbolId == ArgumentsSymbol;
}

std::vector<unsigned> FunctionState::OuterVariablesOf(unsigned LoopPc) const
{
    auto Found = OuterVariables.find(LoopPc);
    return Found == OuterVariables.end() ? std::vector<unsigned>() : Found->second;
}

bool FunctionState::IsPrivateHere(const std::string &Name) const
{
    return InnermostClass != None && LooksPrivate(Name);
}

std::string FunctionState::MemberText(const std::string &Object, unsigned NameIndex) const
{
    const auto &Name = Proto.Constants.at(NameIndex);
    if (Name.Kind == ConstantKind::String && IsPrivateHere(Name.Text))
        return Object + "[" + QuoteString(Name.Text) + "]";
    return Astra::MemberText(Object, Proto, NameIndex, Settings);
}

std::string FunctionState::ImportText(std::uint32_t Path) const
{
    std::string Text = GlobalText(Proto, (Path >> 20) & 1023);
    for (unsigned Position = 1; Position < Path >> 30; ++Position)
        Text = MemberText(Text, (Path >> (20 - 10 * Position)) & 1023);
    return Text;
}

// Trying again in another way

void FunctionState::StartAgain()
{
    for (unsigned SymbolId : LoopVariables)
        Program.Symbols[SymbolId].IsParameter = false;
    LoopVariables.clear();
    NeedsResults = false;
    NeedsResultBase = false;
    NeedsArguments = false;
    NewClass = {};
    CanReuseClosures = true;
}

void FunctionState::UseStateMachine()
{
    UsesStateMachine = true;
    UseSafeCaptures();
}

void FunctionState::UseSafeCaptures()
{
    UsesSafeCaptures = true;
    FinishedClosures.clear();
    for (unsigned Register : SharedRegisters)
    {
        BoxedRegisters.insert(Register);
        Program.Symbols[Registers[Register]].IsBoxed = true;
    }
    for (unsigned SymbolId : SharedSymbols)
    {
        Program.Symbols[SymbolId].IsBoxed = true;
        Program.Symbols[SymbolId].IsShared = false;
    }
    SharedRegisters.clear();
    LimitBoxes();
}

void FunctionState::LimitBoxes()
{
    constexpr std::size_t MaxBoxes = 100;
    if (BoxedRegisters.empty() || SharedSymbols.size() <= MaxBoxes)
        return;
    for (auto &[Pc, SymbolIds] : OuterVariables)
        std::erase_if(SymbolIds, [&](unsigned SymbolId) { return SharedSymbols.contains(SymbolId); });
    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
        for (unsigned Register : BoxedRegisters)
            for (auto *Symbols : {&ReadSymbols, &WriteSymbols})
                if (unsigned &SymbolId = (*Symbols)[Node][Register]; SharedSymbols.contains(SymbolId))
                    SymbolId = Registers[Register];
    SharedSymbols.clear();
    for (unsigned Register : BoxedRegisters)
        SharedSymbols.insert(Registers[Register]);
}
}
