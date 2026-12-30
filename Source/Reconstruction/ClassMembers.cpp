#include "ClassMembers.hpp"

#include "Identifiers.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <set>

namespace Astra
{
namespace
{
bool CreatesFunction(const Instruction &Instr)
{
    return Instr.Op == Opcode::NewClosure || Instr.Op == Opcode::DuplicateClosure;
}

bool IsBetweenMembers(const Instruction &Instr)
{
    return CreatesFunction(Instr) || Instr.Op == Opcode::NewClassMember || WritesRegisterA(Instr.Op);
}

// Finding the names of private fields

class PrivateNamer
{
public:
    PrivateNamer(const Chunk &Bytecode, const Constant &Shape, const std::vector<ClassMethod> &Methods,
                 const std::vector<PrivateNames> &OuterClasses, const Options &Settings)
        : Bytecode(Bytecode), Methods(Methods), Settings(Settings), Ideas(Shape.PrivateFieldCount)
    {
        Result.Fields.resize(Shape.PrivateFieldCount);
        Result.Methods.resize(Shape.PrivateMethodCount);
        for (const auto &Outer : OuterClasses)
        {
            Used.insert(Outer.Fields.begin(), Outer.Fields.end());
            Used.insert(Outer.Methods.begin(), Outer.Methods.end());
        }
    }

    PrivateNames Choose()
    {
        NameMethods();
        if (Settings.Naming != VariableNaming::Generic)
            for (const auto &Method : Methods)
                FindIdeas(Method);
        for (std::size_t Index = 0; Index < Ideas.size(); ++Index)
        {
            const std::string Number = std::to_string(Index + 1);
            Result.Fields[Index] = MakeUnique(Ideas[Index].Name.empty() ? "_Field" + Number : Ideas[Index].Name);
        }
        return std::move(Result);
    }

private:
    enum class Source
    {
        Getter,
        Constructor,
        Setter,
        OtherMethod,
        Nothing
    };

    struct Idea
    {
        Source From = Source::Nothing;
        std::string Name;
    };

    const Chunk &Bytecode;
    const std::vector<ClassMethod> &Methods;
    const Options &Settings;
    PrivateNames Result;
    std::vector<Idea> Ideas;
    std::set<std::string> Used;

    std::string MakeUnique(const std::string &Name)
    {
        std::string Unique = Name;
        for (unsigned Number = 2; !Used.insert(Unique).second; ++Number)
            Unique = Name + std::to_string(Number);
        return Unique;
    }

    void NameMethods()
    {
        for (const auto &Method : Methods)
        {
            if (!Method.IsPrivate || Method.PrivateIndex >= Result.Methods.size())
                continue;
            const bool HasName = LooksPrivate(Method.Name) && IsIdentifier(Method.Name);
            Result.Methods[Method.PrivateIndex] =
                MakeUnique(HasName ? Method.Name : "_Method" + std::to_string(Method.PrivateIndex + 1));
        }
    }

    void AddIdea(const Instruction &Access, Source From, std::string_view Text)
    {
        const unsigned Index = Access.AccessedMember().Index;
        while (Text.starts_with('_'))
            Text.remove_prefix(1);
        if (Index >= Ideas.size() || From >= Ideas[Index].From || Text == "self" || !IsIdentifier(Text))
            return;
        Ideas[Index] = {From, "_" + ToCase(Text, Settings.Casing)};
    }

    void FindIdeas(const ClassMethod &Method)
    {
        const auto &Proto = Bytecode.Prototypes[Method.PrototypeId];
        auto IsFieldAccess = [&](const Instruction &Instr, Opcode Op)
        {
            return Instr.Op == Op && int(Instr.C) == Method.ClassUpvalue && !Instr.AccessedMember().IsMethod;
        };

        const auto &Code = Proto.Instructions;
        for (std::size_t Node = 0; Node + 1 < Code.size() && Node < 2; ++Node)
        {
            const bool IsReturned =
                Code[Node + 1].Op == Opcode::Return && Code[Node + 1].B == 2 && Code[Node + 1].A == Code[Node].A;
            if (IsFieldAccess(Code[Node], Opcode::GetPrivateField) && IsReturned)
                AddIdea(Code[Node], Source::Getter, FieldOfGetter(Method.Name));
        }

        const std::string SetterField = NameAfter(Method.Name, {"Set", "set"});
        for (unsigned Node = 0; Node < Code.size(); ++Node)
        {
            if (!IsFieldAccess(Code[Node], Opcode::SetPrivateField))
                continue;
            if (Code[Node].A > 0 && Code[Node].A < Proto.ParameterCount)
                AddIdea(Code[Node], Source::Setter, SetterField);
            const Source From = Method.Name == "__init" ? Source::Constructor : Source::OtherMethod;
            AddIdea(Code[Node], From, StoredName(Proto, Node));
        }
    }

    static std::string NameAfter(const std::string &Name, const std::vector<std::string> &Starts)
    {
        for (const auto &Start : Starts)
            if (Name.starts_with(Start) && Name.size() > Start.size())
                return Name.substr(Start.size());
        return {};
    }

    static std::string FieldOfGetter(const std::string &Name)
    {
        const std::string Field = NameAfter(Name, {"Get", "get"});
        return Field.empty() && !Name.starts_with("__") ? Name : Field;
    }

    static std::string StoredName(const Prototype &Proto, unsigned Node)
    {
        const auto &Store = Proto.Instructions[Node];
        for (const auto &Local : Proto.Locals)
            if (Local.Register == Store.A && Local.StartPc <= Store.Pc && Store.Pc < Local.EndPc)
                return Local.Name;
        while (Node-- > 0)
        {
            const auto &Writer = Proto.Instructions[Node];
            const auto Written = WrittenRegisters(Writer, Proto);
            if (std::find(Written.begin(), Written.end(), Store.A) == Written.end())
                continue;
            return Writer.Op == Opcode::GetTableString ? Proto.Constants[Writer.Aux].Text : std::string();
        }
        return {};
    }
};
}

// Finding the methods of a class

const Instruction *FindNewMember(const Instruction &Closure, const Prototype &Proto)
{
    const int Next = Proto.InstructionAt(Closure.NextPc);
    if (Next < 0)
        return nullptr;
    const auto &Member = Proto.Instructions[unsigned(Next)];
    return Member.Op == Opcode::NewClassMember && Member.C == Closure.A ? &Member : nullptr;
}

std::vector<ClassMethod> FindClassMethods(const Instruction &NewClass, const Prototype &Proto)
{
    std::vector<ClassMethod> Methods;
    const int First = Proto.InstructionAt(NewClass.NextPc);
    for (std::size_t Node = First < 0 ? Proto.Instructions.size() : unsigned(First); Node < Proto.Instructions.size();
         ++Node)
    {
        const auto &Closure = Proto.Instructions[Node];
        if (!IsBetweenMembers(Closure) || Closure.Op == Opcode::NewClass)
            break;
        const Instruction *Member = CreatesFunction(Closure) ? FindNewMember(Closure, Proto) : nullptr;
        if (!Member || Member->A != NewClass.A)
            continue;

        ClassMethod Method;
        Method.PrototypeId = Closure.Op == Opcode::NewClosure ? Proto.Children[unsigned(Closure.D)]
                                                              : Proto.Constants[unsigned(Closure.D)].Index;
        Method.IsPrivate = Member->B != 0;
        if (Method.IsPrivate)
            Method.PrivateIndex = Member->Aux;
        else
            Method.Name = Proto.Constants[Member->Aux].Text;
        for (std::size_t Index = 0; Index < Closure.Captures.size() && Method.ClassUpvalue < 0; ++Index)
            if (Closure.Captures[Index].Kind == CaptureKind::Value && Closure.Captures[Index].Index == NewClass.A)
                Method.ClassUpvalue = int(Index);
        Methods.push_back(std::move(Method));
    }
    return Methods;
}

// Private names

PrivateNames ChoosePrivateNames(const Chunk &Bytecode, const Constant &Shape, const std::vector<ClassMethod> &Methods,
                                const std::vector<PrivateNames> &OuterClasses, const Options &Settings)
{
    std::vector<ClassMethod> Named = Methods;
    for (auto &Method : Named)
        if (Method.IsPrivate)
            Method.Name = Bytecode.Prototypes[Method.PrototypeId].Name;
    return PrivateNamer(Bytecode, Shape, Named, OuterClasses, Settings).Choose();
}

bool LooksPrivate(const std::string &Name)
{
    return Name.starts_with('_') && !Name.starts_with("__");
}
}
