#include "InstructionTranslator.hpp"

#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Literals.hpp"
#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "SourceText.hpp"

namespace Astra
{
namespace
{
// The table of operators

struct BinaryOperator
{
    const char *Text;
    bool IsLeftConstant = false;
    bool IsRightConstant = false;
};

BinaryOperator FindOperator(Opcode Op)
{
    switch (Op)
    {
    case Opcode::Add:
        return {"+"};
    case Opcode::Subtract:
        return {"-"};
    case Opcode::Multiply:
        return {"*"};
    case Opcode::Divide:
        return {"/"};
    case Opcode::Modulo:
        return {"%"};
    case Opcode::Power:
        return {"^"};
    case Opcode::FloorDivide:
        return {"//"};
    case Opcode::And:
        return {"and"};
    case Opcode::Or:
        return {"or"};

    case Opcode::AddConstant:
        return {"+", false, true};
    case Opcode::SubtractConstant:
        return {"-", false, true};
    case Opcode::MultiplyConstant:
        return {"*", false, true};
    case Opcode::DivideConstant:
        return {"/", false, true};
    case Opcode::ModuloConstant:
        return {"%", false, true};
    case Opcode::PowerConstant:
        return {"^", false, true};
    case Opcode::FloorDivideConstant:
        return {"//", false, true};
    case Opcode::AndConstant:
        return {"and", false, true};
    case Opcode::OrConstant:
        return {"or", false, true};

    case Opcode::ConstantSubtract:
        return {"-", true, false};
    case Opcode::ConstantDivide:
        return {"/", true, false};
    default:
        throw Error("Internal: instruction is not an operator");
    }
}

unsigned FieldNameIndex(const Instruction &Instr)
{
    bool IsUserdata = Instr.Op == Opcode::GetUserdataString || Instr.Op == Opcode::SetUserdataString ||
                      Instr.Op == Opcode::NameCallUserdata;
    return IsUserdata ? Instr.Aux & 65535 : Instr.Aux;
}
}

// Small helpers

InstructionTranslator::InstructionTranslator(FunctionState &Function)
    : Function(Function), Program(Function.Program), Proto(Function.Proto), Names(Function), Open(Function),
      Closures(Function), Classes(Function)
{
}

bool InstructionTranslator::HasUnfinishedClass() const
{
    return Classes.HasUnfinishedClass();
}

bool InstructionTranslator::HasUnfinishedCall() const
{
    return Open.HasExpression() || !MethodName.empty();
}

void InstructionTranslator::ForgetUnfinishedCall()
{
    MethodName.clear();
    MethodObject.clear();
    Open.Forget();
}

std::string InstructionTranslator::Read(unsigned Register, const Instruction &Instr) const
{
    return Function.ReadText(Register, Instr.Pc);
}

void InstructionTranslator::StartMethodCall(const Instruction &Instr, const std::string &Name)
{
    MethodName = Name;
    MethodObject = Read(Instr.B, Instr);
    MethodRegister = Instr.A;
    IsPrivateMethod = Instr.Op == Opcode::GetPrivateField;
    SetHint(Instr, Names.Get(Function.ReadSymbol(Instr.B, Instr.Pc)));
}

void InstructionTranslator::SetHint(const Instruction &Instr, std::string Hint)
{
    Names.Set(Function.WrittenSymbol(Instr.A, Instr.Pc), std::move(Hint));
}

void InstructionTranslator::Emit(std::string Text, StatementList &Out) const
{
    Out.push_back(MakeStatement(StatementKind::Raw, std::move(Text)));
}

// All instructions

void InstructionTranslator::Translate(const Instruction &Instr, StatementList &Out)
{
    auto Set = [&](std::string Value, bool IsPure = false)
    {
        Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, std::move(Value), IsPure));
    };

    switch (Instr.Op)
    {
    case Opcode::Nop:
    case Opcode::Break:
    case Opcode::Coverage:
    case Opcode::PrepareVarargs:
    case Opcode::FastCall:
    case Opcode::FastCall1:
    case Opcode::FastCall2:
    case Opcode::FastCall2Constant:
    case Opcode::FastCall3:
    case Opcode::FastProtectedCall:
    case Opcode::FinishConstruct:
        break;

    case Opcode::LoadNil:
        Set("nil", true);
        break;
    case Opcode::LoadBoolean:
        Set(Instr.B ? "true" : "false", true);
        break;
    case Opcode::LoadNumber:
        Set(std::to_string(Instr.D), true);
        break;
    case Opcode::LoadConstant:
        TranslateConstant(Instr, unsigned(Instr.D), Out);
        break;
    case Opcode::LoadConstantExtended:
        TranslateConstant(Instr, Instr.Aux, Out);
        break;
    case Opcode::Move:
        SetHint(Instr, Names.Get(Function.ReadSymbol(Instr.B, Instr.Pc)));
        Set(Read(Instr.B, Instr), true);
        break;

    case Opcode::GetGlobal:
        SetHint(Instr, Proto.Constants[Instr.Aux].Text);
        Set(GlobalText(Proto, Instr.Aux));
        break;
    case Opcode::SetGlobal:
        Emit(GlobalText(Proto, Instr.Aux) + " = " + Read(Instr.A, Instr), Out);
        break;
    case Opcode::GetImport:
    {
        std::string Path = Function.ImportText(Instr.Aux);
        SetHint(Instr, Path);
        Function.ImportPaths.insert(Path);
        Set(Path, true);
        break;
    }

    case Opcode::GetUpvalue:
        Names.NameUpvalue(Instr);
        Set(Function.Upvalues.at(Instr.B).Value, true);
        break;
    case Opcode::SetUpvalue:
        if (!Function.Upvalues.at(Instr.B).IsReference)
            throw Error("SETUPVAL targets a copy capture");
        Emit(Function.Upvalues[Instr.B].Value + " = " + Read(Instr.A, Instr), Out);
        break;
    case Opcode::CloseUpvalues:
        for (unsigned Register : Function.BoxedRegisters)
            if (Register >= Instr.A)
            {
                const unsigned SymbolId = Function.ReadSymbol(Register, Instr.Pc);
                if (!Program.Symbols[SymbolId].IsBoxed)
                    continue;
                std::string Box = SymbolPlaceholder(SymbolId);
                Emit(Box + " = { " + Box + "[1] }", Out);
            }
        break;

    case Opcode::GetTable:
        Set(Read(Instr.B, Instr) + "[" + Read(Instr.C, Instr) + "]");
        break;
    case Opcode::SetTable:
        Emit(Read(Instr.B, Instr) + "[" + Read(Instr.C, Instr) + "] = " + Read(Instr.A, Instr), Out);
        break;
    case Opcode::GetTableNumber:
        Set(Read(Instr.B, Instr) + "[" + std::to_string(Instr.C + 1) + "]");
        break;
    case Opcode::SetTableNumber:
        Emit(Read(Instr.B, Instr) + "[" + std::to_string(Instr.C + 1) + "] = " + Read(Instr.A, Instr), Out);
        break;
    case Opcode::GetTableString:
    case Opcode::GetUserdataString:
        Names.NameMember(Instr, Proto.Constants[FieldNameIndex(Instr)].Text);
        Set(Function.MemberText(Read(Instr.B, Instr), FieldNameIndex(Instr)));
        break;
    case Opcode::SetTableString:
    case Opcode::SetUserdataString:
        Emit(Function.MemberText(Read(Instr.B, Instr), FieldNameIndex(Instr)) + " = " + Read(Instr.A, Instr), Out);
        break;
    case Opcode::NewTable:
    case Opcode::DuplicateTable:
    case Opcode::Construct:
        TranslateTable(Instr, Out);
        break;
    case Opcode::SetList:
        TranslateList(Instr, Out);
        break;

    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
        TranslateClosure(Instr, Out);
        break;
    case Opcode::NameCall:
    case Opcode::NameCallUserdata:
        StartMethodCall(Instr, Proto.Constants.at(FieldNameIndex(Instr)).Text);
        break;
    case Opcode::Call:
    case Opcode::CallFeedback:
        TranslateCall(Instr, Out);
        break;
    case Opcode::Return:
        TranslateReturn(Instr, Out);
        break;
    case Opcode::GetVarargs:
        TranslateVarargs(Instr, Out);
        break;

    case Opcode::Add:
    case Opcode::Subtract:
    case Opcode::Multiply:
    case Opcode::Divide:
    case Opcode::Modulo:
    case Opcode::Power:
    case Opcode::FloorDivide:
    case Opcode::And:
    case Opcode::Or:
    case Opcode::AddConstant:
    case Opcode::SubtractConstant:
    case Opcode::MultiplyConstant:
    case Opcode::DivideConstant:
    case Opcode::ModuloConstant:
    case Opcode::PowerConstant:
    case Opcode::FloorDivideConstant:
    case Opcode::AndConstant:
    case Opcode::OrConstant:
    case Opcode::ConstantSubtract:
    case Opcode::ConstantDivide:
        TranslateOperator(Instr, Out);
        break;
    case Opcode::Not:
        Set("(not " + Read(Instr.B, Instr) + ")", true);
        break;
    case Opcode::Negate:
        Set("(-" + Read(Instr.B, Instr) + ")");
        break;
    case Opcode::Length:
        Set("(#" + Read(Instr.B, Instr) + ")");
        break;
    case Opcode::Concat:
        TranslateConcat(Instr, Out);
        break;

    case Opcode::NewClass:
        Classes.Start(Instr, Out);
        break;
    case Opcode::NewClassMember:
        Classes.FinishMethod(Out);
        break;
    case Opcode::GetPrivateField:
    {
        const std::string &Name = Classes.PrivateName(Instr);
        if (IsMethodLookup(Instr))
        {
            StartMethodCall(Instr, Name);
            break;
        }
        Names.NameMember(Instr, Name);
        Set(Read(Instr.B, Instr) + "." + Name);
        break;
    }
    case Opcode::SetPrivateField:
        Emit(Read(Instr.B, Instr) + "." + Classes.PrivateName(Instr) + " = " + Read(Instr.A, Instr), Out);
        break;

    case Opcode::NativeCall:
        throw Error("NATIVECALL is a runtime patch; supply original serialized bytecode");
    default:
        throw StructureError("unhandled control instruction " + OpcodeName(Instr.Op));
    }
}

// Conditions

JumpTest InstructionTranslator::ReadTest(const Instruction &Instr) const
{
    const std::string Left = Read(Instr.A, Instr);
    const bool IsNotEqual = (Instr.Aux >> 31) != 0;
    auto Compare = [&](const char *Operator, const char *Swapped)
    {
        const std::string Right = Read(Instr.Aux, Instr);
        return Instr.A > Instr.Aux ? Right + Swapped + Left : Left + Operator + Right;
    };

    switch (Instr.Op)
    {
    case Opcode::JumpIf:
    case Opcode::JumpIfNot:
        return {Left, false, Instr.Op == Opcode::JumpIf};
    case Opcode::JumpIfEqual:
    case Opcode::JumpIfNotEqual:
        return {Left + " == " + Read(Instr.Aux, Instr), true, Instr.Op == Opcode::JumpIfEqual};
    case Opcode::JumpIfLessEqual:
    case Opcode::JumpIfNotLessEqual:
        return {Compare(" <= ", " >= "), true, Instr.Op == Opcode::JumpIfLessEqual};
    case Opcode::JumpIfLess:
    case Opcode::JumpIfNotLess:
        return {Compare(" < ", " > "), true, Instr.Op == Opcode::JumpIfLess};
    case Opcode::JumpCompareNil:
        return {Left + " == nil", true, !IsNotEqual};
    case Opcode::JumpCompareBoolean:
        return {Left + " == " + ((Instr.Aux & 1) ? "true" : "false"), true, !IsNotEqual};
    case Opcode::JumpCompareNumber:
    case Opcode::JumpCompareString:
        return {Left + " == " + ConstantText(Proto, Instr.Aux & 0xffffff, Function.Settings), true, !IsNotEqual};
    default:
        throw StructureError("unsupported conditional branch");
    }
}

std::string InstructionTranslator::ConditionText(const Instruction &Instr) const
{
    JumpTest Test = ReadTest(Instr);
    return Test.JumpsWhenTrue ? Test.Text : "not (" + Test.Text + ")";
}

// Constants and functions

void InstructionTranslator::TranslateConstant(const Instruction &Instr, unsigned Index, StatementList &Out)
{
    const auto &Value = Proto.Constants.at(Index);
    if (Value.Kind == ConstantKind::String)
        SetHint(Instr, Value.Text);
    Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, ConstantText(Proto, Index, Function.Settings), true));
}

void InstructionTranslator::TranslateClosure(const Instruction &Instr, StatementList &Out)
{
    if (Classes.CreatesMethod(Instr))
    {
        Classes.AddMethod(Instr, Closures.Translate(Instr, Out));
        return;
    }

    unsigned Target = Function.WrittenSymbol(Instr.A, Instr.Pc);
    auto &Variable = Program.Symbols[Target];
    Variable.MustKeep = true;

    const auto &Name = Program.Bytecode.Prototypes[ClosureTranslator::CreatedPrototype(Instr, Proto)].Name;
    bool IsSameName = IsIdentifier(Name) && Variable.Name == ToPascalCase(Name);
    if (!Name.empty() && (Variable.Name.starts_with("Value") || IsSameName))
        Program.SetName(Target, Name, true);

    const std::size_t Start = Out.size();
    auto Known = Function.FinishedClosures.find(Instr.Pc);
    if (Function.CanReuseClosures && Known != Function.FinishedClosures.end())
    {
        Out.insert(Out.end(), Known->second.Copies.begin(), Known->second.Copies.end());
        Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, Known->second.Text));
        return;
    }
    SetHint(Instr, Name);
    std::string Text = Closures.Translate(Instr, Out);
    Function.FinishedClosures[Instr.Pc] = {{Out.begin() + std::ptrdiff_t(Start), Out.end()}, Text};
    Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, std::move(Text)));
}

// Calls and returns

void InstructionTranslator::AssignRange(const Instruction &Instr, unsigned Count, const std::string &Text,
                                        bool IsMultiValue, StatementList &Out) const
{
    if (!Count)
    {
        Emit(Text, Out);
        return;
    }

    std::vector<unsigned> Targets;
    std::vector<std::string> TargetTexts;
    bool HasBox = false;
    for (unsigned Index = 0; Index < Count; ++Index)
    {
        Targets.push_back(Function.WrittenSymbol(Instr.A + Index, Instr.Pc));
        TargetTexts.push_back(Function.SymbolText(Targets.back()));
        HasBox |= Program.Symbols[Targets.back()].IsBoxed;
    }
    if (HasBox)
    {
        Emit(Join(TargetTexts) + " = " + Text, Out);
        return;
    }
    Statement Assignment = MakeStatement(StatementKind::Assign, Text);
    Assignment.Targets = std::move(Targets);
    Assignment.IsCall = IsMultiValue;
    Out.push_back(std::move(Assignment));
}

std::string InstructionTranslator::CalleeOfMethod(std::vector<std::string> &Arguments, StatementList &Out)
{
    if (!IsIdentifier(MethodName))
        throw Error("NAMECALL contains a method name that cannot be expressed with colon syntax");
    if (IsPrivateMethod || !Function.IsPrivateHere(MethodName))
        return MethodObject + ":" + MethodName;

    if (!AsSymbol(MethodObject))
    {
        const unsigned Object = Program.AddSymbol("Object", Function.Id, {.MustKeep = true});
        Out.push_back(MakeAssignment(Object, MethodObject));
        MethodObject = SymbolPlaceholder(Object);
    }
    Arguments.insert(Arguments.begin(), MethodObject);
    return MethodObject + "[" + QuoteString(MethodName) + "]";
}

void InstructionTranslator::TranslateCall(const Instruction &Instr, StatementList &Out)
{
    const bool IsMethod = !MethodName.empty() && MethodRegister == Instr.A;
    const std::string Method = IsMethod ? MethodName : "";
    const unsigned FirstArgument = Instr.A + (IsMethod ? 2 : 1);

    std::vector<std::string> Arguments;
    if (Instr.B)
        for (unsigned Register = FirstArgument; Register < Instr.A + Instr.B; ++Register)
            Arguments.push_back(Read(Register, Instr));
    else
        Arguments = Open.Take(Instr, FirstArgument, "CallArguments", Out);

    const std::string Callee = IsMethod ? CalleeOfMethod(Arguments, Out) : Read(Instr.A, Instr);
    std::string Text = Callee + "(" + Join(Arguments) + ")";
    std::string ResultName = Names.NameCallResult(Instr, Method);
    MethodName.clear();
    MethodObject.clear();

    if (Instr.C)
        AssignRange(Instr, Instr.C - 1, Text, !HasSingleResult(Instr), Out);
    else if (Open.TryKeep(Instr, Text))
        Names.SetLastArgument(ResultName);
    else
        Open.Store(Instr, "table.pack(" + Text + ")", Out);
}

bool InstructionTranslator::HasSingleResult(const Instruction &Call) const
{
    constexpr unsigned MaxSearchSteps = 16;

    if (Call.HasOneResult)
        return true;
    unsigned Node = Function.NodeAt(Call.Pc);
    for (unsigned Step = 0; Node-- > 0 && Step < MaxSearchSteps; ++Step)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (!IsFastCall(Instr.Op))
            continue;
        bool BelongsToCall = Instr.Pc + Instr.C + 1 == Call.Pc;
        if (!BelongsToCall || Instr.Op == Opcode::FastProtectedCall || Instr.Op == Opcode::FinishConstruct)
            return false;

        switch (Builtin(Instr.A))
        {
        case Builtin::None:
        case Builtin::Assert:
        case Builtin::MathFrexp:
        case Builtin::MathModf:
        case Builtin::StringByte:
        case Builtin::TableInsert:
        case Builtin::TableUnpack:
        case Builtin::SelectVararg:
        case Builtin::BufferWriteU8:
        case Builtin::BufferWriteU16:
        case Builtin::BufferWriteU32:
        case Builtin::BufferWriteF32:
        case Builtin::BufferWriteF64:
            return false;
        default:
            return Instr.A < unsigned(Builtin::StableCount);
        }
    }
    return false;
}

void InstructionTranslator::TranslateReturn(const Instruction &Instr, StatementList &Out)
{
    std::vector<std::string> Values;
    if (Instr.B)
        for (unsigned Index = 0; Index < Instr.B - 1; ++Index)
            Values.push_back(Read(Instr.A + Index, Instr));
    else
        Values = Open.Take(Instr, Instr.A, "ReturnValues", Out);
    Out.push_back(MakeStatement(StatementKind::Return, Join(Values)));
}

// Operators, tables, and lists

void InstructionTranslator::TranslateOperator(const Instruction &Instr, StatementList &Out)
{
    auto Operator = FindOperator(Instr.Op);
    auto Operand = [&](unsigned Number, bool IsConstant)
    {
        return IsConstant ? ConstantText(Proto, Number, Function.Settings) : Read(Number, Instr);
    };

    std::string Left = Operand(Instr.B, Operator.IsLeftConstant);
    std::string Right = Operand(Instr.C, Operator.IsRightConstant);
    std::string Text = "(" + Left + " " + Operator.Text + " " + Right + ")";
    Names.NameOperation(Instr);
    Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, Text));
}

void InstructionTranslator::TranslateConcat(const Instruction &Instr, StatementList &Out)
{
    std::vector<std::string> Parts;
    for (unsigned Register = Instr.B; Register <= Instr.C; ++Register)
        Parts.push_back(Read(Register, Instr));
    Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, "(" + Join(Parts, " .. ") + ")"));
}

void InstructionTranslator::TranslateTable(const Instruction &Instr, StatementList &Out)
{
    std::vector<TableField> Fields;
    if (Instr.Op == Opcode::DuplicateTable)
        Fields = TemplateFields(Proto, unsigned(Instr.D), Function.Settings);
    else if (Instr.Op == Opcode::Construct)
        Fields = TemplateFields(Proto, Proto.Feedback.at(Instr.Aux).Value, Function.Settings);
    Statement Table = Function.AssignRegister(Instr.A, Instr.Pc, TableText(Fields, Function.Settings));
    if (Table.Kind == StatementKind::Assign)
    {
        Table.IsTableConstructor = true;
        Table.Fields = std::move(Fields);
    }
    Out.push_back(std::move(Table));
}

void InstructionTranslator::TranslateList(const Instruction &Instr, StatementList &Out)
{
    if (!Instr.C)
    {
        Open.TakeForList(Instr, Out);
        return;
    }
    std::string List = Read(Instr.A, Instr);
    for (unsigned Index = 0; Index < Instr.C - 1; ++Index)
        Out.push_back(MakeListItem(List, Instr.Aux + Index, Read(Instr.B + Index, Instr)));
}

void InstructionTranslator::TranslateVarargs(const Instruction &Instr, StatementList &Out)
{
    if (Instr.B > 1)
    {
        AssignRange(Instr, Instr.B - 1, "...", true, Out);
        return;
    }
    if (!Instr.B && Open.TryKeep(Instr, "..."))
        return;

    Function.NeedsArguments = true;
    std::string Arguments = SymbolPlaceholder(Function.ArgumentsSymbol);
    if (Instr.B)
        Emit("table.unpack(" + Arguments + ", 1, 0)", Out);
    else
        Open.Store(Instr, Arguments, Out);
}
}
