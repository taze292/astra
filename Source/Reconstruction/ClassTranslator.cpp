#include "ClassTranslator.hpp"

#include "Placeholders.hpp"
#include "SourceText.hpp"
#include "StatementWriter.hpp"

namespace Astra
{
ClassTranslator::ClassTranslator(FunctionState &Function)
    : Function(Function), Program(Function.Program), Proto(Function.Proto)
{
}

bool ClassTranslator::HasUnfinishedClass() const
{
    return NewClass != nullptr;
}

bool ClassTranslator::CreatesMethod(const Instruction &Closure) const
{
    const Instruction *Member = FindNewMember(Closure, Proto);
    return NewClass && Member && Member->A == NewClass->A;
}

// Reading a class

void ClassTranslator::Start(const Instruction &Instr, StatementList &Out)
{
    constexpr unsigned NoSuper = 255;

    const auto &Shape = Proto.Constants.at(Instr.Aux);
    const std::string &Name = Proto.Constants.at(Shape.Index).Text;
    NewClass = &Instr;
    Super = Instr.B == NoSuper ? std::string() : Function.ReadText(Instr.B, Instr.Pc);
    Methods = FindClassMethods(Instr, Proto);
    MethodTexts.clear();

    unsigned SymbolId = Function.WrittenSymbol(Instr.A, Instr.Pc);
    if (Function.UsesStateMachine || Program.Symbols[SymbolId].IsBoxed)
        SymbolId = Program.AddSymbol(Name, Function.Id);
    Program.SetName(SymbolId, Name, true);
    Program.Symbols[SymbolId].MustKeep = true;
    Program.Symbols[SymbolId].IsClass = true;

    Function.NewClass = {Instr.A, SymbolId, unsigned(Program.Classes.size())};
    Program.Classes.push_back(
        {Name, Function.InnermostClass,
         ChoosePrivateNames(Program.Bytecode, Shape, Methods, OuterClasses(), Function.Settings)});
    if (Methods.empty())
        Finish(Out);
}

std::vector<PrivateNames> ClassTranslator::OuterClasses() const
{
    std::vector<PrivateNames> Result;
    for (unsigned Outer = Function.InnermostClass; Outer != None; Outer = Program.Classes[Outer].Outer)
        Result.push_back(Program.Classes[Outer].Private);
    return Result;
}

void ClassTranslator::AddMethod(const Instruction &Closure, const std::string &Text)
{
    const Instruction &Member = *FindNewMember(Closure, Proto);
    const bool IsPrivate = Member.B != 0;
    const auto &Private = Program.Classes[Function.NewClass.Id].Private.Methods;
    if (IsPrivate && Member.Aux >= Private.size())
        throw Error("Private class method index out of range");
    const std::string &Name = IsPrivate ? Private[Member.Aux] : Proto.Constants[Member.Aux].Text;
    MethodTexts.push_back((IsPrivate ? "private function " : "function ") + Name +
                          Text.substr(std::string_view("function").size()));
}

void ClassTranslator::FinishMethod(StatementList &Out)
{
    if (!NewClass)
        throw Error("NEWCLASSMEMBER does not belong to a class");
    if (MethodTexts.size() == Methods.size())
        Finish(Out);
}

// Writing it

std::string ClassTranslator::FieldLines() const
{
    const auto &Shape = Proto.Constants[NewClass->Aux];
    const std::string LineStart = Indentation(Function.Settings);
    std::string Text;
    for (auto [Name, IsMethod] : Shape.Entries)
        if (!IsMethod)
            Text += LineStart + "public " + Proto.Constants[Name].Text + "\n";
    for (const auto &Name : Program.Classes[Function.NewClass.Id].Private.Fields)
        Text += LineStart + "private " + Name + "\n";
    return Text;
}

void ClassTranslator::Finish(StatementList &Out)
{
    const auto Class = Function.NewClass;
    const bool IsOpen = (NewClass->C & 1) != 0;
    std::string Members = FieldLines();
    for (const auto &Method : MethodTexts)
    {
        AddBlankLines(Members, Function.Settings);
        Members += Indentation(Function.Settings) + IndentLines(Method, Function.Settings) + "\n";
    }

    Statement Definition = MakeStatement(StatementKind::Class, IsOpen ? "open class" : "class");
    Definition.Text += (Super.empty() ? "" : " extends " + Super) + "\n" + Members + "end";
    Definition.Targets = {Class.SymbolId};
    Out.push_back(std::move(Definition));

    const Instruction &Instr = *NewClass;
    NewClass = nullptr;
    Function.NewClass = {};
    if (Function.WrittenSymbol(Instr.A, Instr.Pc) != Class.SymbolId)
        Out.push_back(Function.AssignRegister(Instr.A, Instr.Pc, SymbolPlaceholder(Class.SymbolId), true));
}

// Private members

const std::string &ClassTranslator::PrivateName(const Instruction &Access) const
{
    const unsigned Id = Function.Upvalues.at(Access.C).Class;
    if (Id == None)
        throw Error("Private class member is used without its class");
    const PrivateMember Member = Access.AccessedMember();
    const auto &Private = Program.Classes[Id].Private;
    const auto &Names = Member.IsMethod ? Private.Methods : Private.Fields;
    if (Member.Index >= Names.size())
        throw Error("Private class member index out of range");
    return Names[Member.Index];
}
}
