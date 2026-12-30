#include "ClosureTranslator.hpp"

#include "ClassMembers.hpp"
#include "FunctionDecompiler.hpp"
#include "Identifiers.hpp"
#include "NameCollector.hpp"
#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "SourceText.hpp"

#include <algorithm>

namespace Astra
{
ClosureTranslator::ClosureTranslator(FunctionState &Function)
    : Function(Function), Program(Function.Program), Proto(Function.Proto)
{
    bool HasCopies =
        std::any_of(Proto.Instructions.begin(), Proto.Instructions.end(),
                    [](const Instruction &Instr)
                    {
                        return std::any_of(Instr.Captures.begin(), Instr.Captures.end(),
                                           [](const Capture &Taken) { return Taken.Kind == CaptureKind::Value; });
                    });
    if (!HasCopies)
        return;
    CountWrites();
    FindLoops();
}

void ClosureTranslator::CountWrites()
{
    for (unsigned SymbolId : Function.Parameters)
        ++WriteCounts[SymbolId];
    for (const auto &Instr : Proto.Instructions)
        for (unsigned Register : WrittenRegisters(Instr, Proto))
        {
            const unsigned SymbolId = Function.WrittenSymbol(Register, Instr.Pc);
            ++WriteCounts[SymbolId];
            LastWriters[SymbolId] = Function.NodeAt(Instr.Pc);
        }
}

void ClosureTranslator::FindLoops()
{
    std::map<unsigned, unsigned> Tails;
    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (Instr.JumpTarget() >= 0 && Instr.JumpTarget() < int(Instr.Pc))
            Tails[Function.NodeAt(unsigned(Instr.JumpTarget()))] = Node;
    }
    for (auto [Head, Tail] : Tails)
        Loops.push_back({Head, Tail, FindKeptRegisters(Head, Tail)});
}

RegisterSet ClosureTranslator::FindKeptRegisters(unsigned Head, unsigned Tail) const
{
    const auto &Flow = Function.Flow;
    Program.Budget.Spend(Tail - Head + 1);
    RegisterSet Kept = Flow.LiveIn[Head];
    for (unsigned Node = Head; Node <= Tail; ++Node)
        for (unsigned Next : Flow.Successors[Node])
            if ((Next < Head || Next > Tail) && Next < Flow.LiveIn.size())
                Kept |= Flow.LiveIn[Next];
    return Kept;
}

unsigned ClosureTranslator::CreatedPrototype(const Instruction &Instr, const Prototype &Proto)
{
    if (Instr.Op == Opcode::NewClosure)
        return Proto.Children.at(unsigned(Instr.D));
    return Proto.Constants.at(unsigned(Instr.D)).Index;
}

// Creating a function

std::string ClosureTranslator::Translate(const Instruction &Instr, StatementList &Out)
{
    NewClosure Closure{Instr, CreatedPrototype(Instr, Proto)};
    const auto &Child = Program.Bytecode.Prototypes[Closure.PrototypeId];
    Program.ParentFunctions[Closure.PrototypeId].insert(Function.Id);

    std::vector<Upvalue> Captures;
    for (const auto &Taken : Instr.Captures)
    {
        Captures.push_back(TranslateCapture(Closure, Taken, Out));
        for (unsigned SymbolId : FindSymbols(Captures.back().Value))
            Program.CapturedSymbols[Closure.PrototypeId].insert(SymbolId);
    }

    FunctionDecompiler Nested(Program, Closure.PrototypeId, std::move(Captures), Function.Depth + 1);
    unsigned Target = Function.WrittenSymbol(Instr.A, Instr.Pc);
    if (Program.ShouldFindExports())
        Program.Exports.AddClosure(Target, Nested.ExportFrame(), Function.ExportFrame, Instr.Pc);
    const Instruction *Member = FindNewMember(Instr, Proto);
    const bool IsClassMethod = Member && Member->A == Function.NewClass.Register;
    Nested.SetInnermostClass(IsClassMethod ? Function.NewClass.Id : Function.InnermostClass);
    if (IsMethodDefinition(Closure) && !Nested.TakesRobloxObject())
        Nested.NameFirstParameterSelf();

    std::string Body = Nested.WriteBody();
    std::string Text = "function" + Nested.ParameterList();
    if (Nested.IsInliningUndone())
        Text += " -- Uninlined by Astra";
    else if (Function.Settings.IncludeLineComments)
    {
        Text += " -- Line: " + (Child.Line ? std::to_string(Child.Line) : "Unknown");
        bool HasLocator = Function.Settings.IncludeGcLocators || Program.ShouldFindExports();
        if (Function.Settings.IncludeFunctionLocators && HasLocator)
        {
            Program.Locators[Closure.PrototypeId] = GcLocatorText(Child, Function.Settings);
            Text += LocatorPlaceholder(Closure.PrototypeId);
        }
    }
    Text += "\n" + Body + "end";
    if (IsClassMethod)
        Nested.UseSelf(Text);

    if (Closure.SelfSymbol == None || Closure.SelfSymbol == Target)
        return Text;
    Out.push_back(MakeAssignment(Closure.SelfSymbol, Text));
    return SymbolPlaceholder(Closure.SelfSymbol);
}

// Captured variables

Upvalue ClosureTranslator::TranslateCapture(NewClosure &Closure, const Capture &Taken, StatementList &Out)
{
    const auto &Instr = Closure.Instr;
    Upvalue Captured;
    if (Taken.Kind == CaptureKind::Upvalue)
    {
        Captured = Function.Upvalues.at(Taken.Index);
        if (Captured.Box.empty())
            return Captured;
        std::string Box = Captured.Box;
        return CaptureCopy(Box, std::move(Captured), Out);
    }

    const unsigned Register = Taken.Index;
    if (Taken.Kind == CaptureKind::Value && Register == Function.NewClass.Register)
    {
        Captured.Value = SymbolPlaceholder(Function.NewClass.SymbolId);
        Captured.Class = Function.NewClass.Id;
        Captured.Name = Program.Classes[Captured.Class].Name;
        return Captured;
    }

    const bool IsItself = Register == Instr.A;
    unsigned SymbolId = IsItself ? Function.WrittenSymbol(Register, Instr.Pc) : Function.ReadSymbol(Register, Instr.Pc);
    Captured.Name = Program.Symbols[SymbolId].Name;
    Captured.IsReference = Taken.Kind == CaptureKind::Reference;
    if (Captured.IsReference)
    {
        if (Program.Symbols[SymbolId].IsBoxed)
            return CaptureCopy(SymbolPlaceholder(Function.Registers[Register]), std::move(Captured), Out);
        Captured.Value = SymbolPlaceholder(SymbolId);
        return Captured;
    }
    if (IsItself)
        return CaptureItself(Closure, std::move(Captured));

    std::string Source = Function.ReadText(Register, Instr.Pc);
    unsigned Node = Function.NodeAt(Instr.Pc);
    if (!Function.BoxedRegisters.contains(Register) &&
        (IsNewEachRound(SymbolId, Register) || NeverChangesAfter(Node, SymbolId, Register)))
    {
        Program.Symbols[SymbolId].MustKeep = true;
        Program.Symbols[SymbolId].IsCaptured = true;
        Captured.Value = Source;
        return Captured;
    }
    return CaptureCopy(Source, std::move(Captured), Out);
}

Upvalue ClosureTranslator::CaptureItself(NewClosure &Closure, Upvalue Captured)
{
    if (Closure.SelfSymbol == None)
    {
        unsigned Target = Function.WrittenSymbol(Closure.Instr.A, Closure.Instr.Pc);
        bool CanUseTarget = !Function.UsesSafeCaptures && !Program.Symbols[Target].IsBoxed && WriteCounts[Target] == 1;
        const auto &Name = Program.Bytecode.Prototypes[Closure.PrototypeId].Name;
        Closure.SelfSymbol = CanUseTarget ? Target
                                          : Program.AddSymbol(Name.empty() ? "RecursiveFunction" : Name, Function.Id,
                                                              {.MustKeep = true, .KeepSpelling = true});
    }
    Captured.Value = SymbolPlaceholder(Closure.SelfSymbol);
    return Captured;
}

Upvalue ClosureTranslator::CaptureCopy(const std::string &Source, Upvalue Captured, StatementList &Out)
{
    const bool HasName = !Captured.Name.empty() && !IsNumberedName(Captured.Name, "Value");
    unsigned Copy = Program.AddSymbol((HasName ? Captured.Name : "Value") + "Capture", Function.Id, {.MustKeep = true});
    Program.Symbols[Copy].IsShared = Captured.IsReference;
    Out.push_back(MakeAssignment(Copy, Source));

    std::string Text = SymbolPlaceholder(Copy);
    if (Captured.IsReference)
    {
        Captured.Box = Text;
        Captured.Value = Text + "[1]";
        return Captured;
    }
    auto Symbols = FindSymbols(Source);
    if (Symbols.size() == 1 && Source == SymbolPlaceholder(Symbols.front()))
        Program.Exports.AddAlias(Copy, Symbols.front());
    Captured.Value = Text;
    return Captured;
}

bool ClosureTranslator::IsNewEachRound(unsigned SymbolId, unsigned Register) const
{
    if (WriteCounts.at(SymbolId) != 1 || Function.UsesSafeCaptures)
        return false;
    auto Writer = LastWriters.find(SymbolId);
    if (Writer == LastWriters.end())
        return true;
    const LoopRange *Innermost = nullptr;
    for (const auto &Loop : Loops)
        if (Loop.Head <= Writer->second && Writer->second <= Loop.Tail)
            Innermost = &Loop;
    if (!Innermost)
        return true;
    return !Function.Settings.PreserveRegisters && !Innermost->KeptRegisters.test(Register);
}

bool ClosureTranslator::NeverChangesAfter(unsigned Node, unsigned SymbolId, unsigned Register) const
{
    if (Function.UsesSafeCaptures)
        return false;
    const unsigned Creation = Node;
    std::vector<bool> IsSeen(Proto.Instructions.size());
    std::vector<unsigned> Pending = Function.Flow.Successors[Creation];
    while (!Pending.empty())
    {
        unsigned Current = Pending.back();
        Pending.pop_back();
        if (Current >= Proto.Instructions.size() || IsSeen[Current])
            continue;
        IsSeen[Current] = true;
        Program.Budget.Spend();

        const auto &Instr = Proto.Instructions[Current];
        auto Written = WrittenRegisters(Instr, Proto);
        bool IsWritten = std::find(Written.begin(), Written.end(), Register) != Written.end() &&
                         Function.WriteSymbols[Current][Register] == SymbolId;
        if (IsWritten)
        {
            bool IsLoopVariable = (Instr.Op == Opcode::GenericForLoop && Register >= Instr.A + 3) ||
                                  (Instr.Op == Opcode::NumericForLoop && Register == Instr.A + 2);
            bool IsNextRound = IsLoopVariable && Instr.JumpTarget() >= 0 && Creation < Current &&
                               Function.NodeAt(unsigned(Instr.JumpTarget())) <= Creation;
            if (!IsNextRound)
                return false;
        }
        const auto &Next = Function.Flow.Successors[Current];
        Pending.insert(Pending.end(), Next.begin(), Next.end());
    }
    return true;
}

// Methods

bool ClosureTranslator::UsesFirstParameter(const Prototype &Child)
{
    bool IsUsed = false;
    for (const auto &Instr : Child.Instructions)
        ForEachReadRegister(Instr, Child.StackSize, [&](unsigned Register) { IsUsed |= Register == 0; });
    return IsUsed;
}

bool ClosureTranslator::IsMethodDefinition(const NewClosure &Closure) const
{
    const auto &Child = Program.Bytecode.Prototypes[Closure.PrototypeId];
    unsigned Next = Function.NodeAt(Closure.Instr.NextPc);
    if (!Child.ParameterCount || !Child.Locals.empty() || Next >= Proto.Instructions.size())
        return false;
    const auto &Store = Proto.Instructions[Next];
    const bool IsClassMember = FindNewMember(Closure.Instr, Proto) != nullptr;
    if (IsClassMember && Store.B == 0 && Proto.Constants[Store.Aux].Text.starts_with("__"))
        return true;
    if (!IsClassMember && (Store.Op != Opcode::SetTableString || Store.A != Closure.Instr.A))
        return false;
    if (!IsClassMember && (Child.Name == "new" || !CallbackFieldParameters(Proto.Constants[Store.Aux].Text).empty()))
        return false;
    if (!IsClassMember && Program.MethodNames.contains(Proto.Constants[Store.Aux].Text) && !UsesFirstParameter(Child))
        return true;
    return std::any_of(Child.Instructions.begin(), Child.Instructions.end(),
                       [](const Instruction &Instr)
                       {
                           return Instr.B == 0 &&
                                  (Instr.Op == Opcode::NameCall || Instr.Op == Opcode::SetTableString ||
                                   Instr.Op == Opcode::GetTableString || Instr.Op == Opcode::GetPrivateField ||
                                   Instr.Op == Opcode::SetPrivateField);
                       });
}
}
