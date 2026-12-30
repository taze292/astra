#include "NameCollector.hpp"

#include "ClosureTranslator.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "Words.hpp"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace Astra
{
namespace
{
constexpr std::size_t MaxNameLength = 40;

bool IsUsefulField(const std::string &Name)
{
    const std::string Pascal = ToPascalCase(Name);
    return IsIdentifier(Name) && !Name.starts_with("__") && Name.size() <= MaxNameLength && Pascal != "Value" &&
           Pascal != "Key" && Pascal != "Index" && Pascal != "Parent";
}

bool IsUsefulText(const std::string &Text)
{
    return Text.size() > 1 && Text.size() <= MaxNameLength && IsLetterOrDigit(Text[0]) && !IsDigit(Text[0]) &&
           std::ranges::all_of(Text, [](char Character) { return IsNameCharacter(Character) || Character == ' '; });
}

class NameCollector
{
public:
    explicit NameCollector(FunctionState &Function)
        : Function(Function), Evidence(Function.Program.Evidence), Proto(Function.Proto)
    {
    }

    void Run()
    {
        for (unsigned SymbolId : Function.Parameters)
            Evidence.CountWrite(SymbolId);
        for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
            if (Function.Flow.IsReachable(Node))
            {
                CountWrites(Proto.Instructions[Node]);
                Visit(Proto.Instructions[Node], Node);
            }
        SuggestCounters();
        SuggestReturned();
        Evidence.AddFunctionName(Function.Id, Proto.Name);
    }

private:
    struct MethodCall
    {
        std::string Name;
        unsigned Object = None;
    };

    struct Counter
    {
        bool StartsAtZero = false;
        unsigned Writes = 0;
        bool AddsOne = false;
        bool AddsMore = false;
    };

    FunctionState &Function;
    NameEvidence &Evidence;
    const Prototype &Proto;
    std::unordered_map<unsigned, MethodCall> MethodCalls;
    std::unordered_map<unsigned, const std::string *> Texts;
    std::unordered_map<unsigned, std::string> Paths;
    std::unordered_map<unsigned, std::string> Members;
    std::unordered_map<unsigned, std::string> CopiedMembers;
    std::unordered_map<unsigned, unsigned> Objects;
    std::unordered_map<unsigned, Counter> Counters;
    std::unordered_map<unsigned, std::string> Tags;
    unsigned OpenRegister = None;
    unsigned OpenResult = None;
    std::unordered_set<unsigned> IndexKeys;
    std::unordered_set<unsigned> Clocks;
    std::unordered_set<unsigned> Returned;
    bool ReturnsMore = false;

    unsigned Read(unsigned Register, const Instruction &Instr) const
    {
        return Function.ReadSymbol(Register, Instr.Pc);
    }

    unsigned Written(const Instruction &Instr) const
    {
        return Function.WrittenSymbol(Instr.A, Instr.Pc);
    }

    static std::string Lookup(const std::unordered_map<unsigned, std::string> &Table, unsigned SymbolId)
    {
        auto Found = Table.find(SymbolId);
        return Found == Table.end() ? std::string() : Found->second;
    }

    static std::string Lookup(const std::unordered_map<unsigned, const std::string *> &Table, unsigned SymbolId)
    {
        auto Found = Table.find(SymbolId);
        return Found == Table.end() ? std::string() : *Found->second;
    }

    std::string StringConstant(unsigned Index) const
    {
        const auto &Value = Proto.Constants.at(Index);
        return Value.Kind == ConstantKind::String ? Value.Text : std::string();
    }

    std::string FieldName(const Instruction &Instr) const
    {
        const bool IsUserdata = Instr.Op == Opcode::GetUserdataString || Instr.Op == Opcode::SetUserdataString ||
                                Instr.Op == Opcode::NameCallUserdata;
        return StringConstant(IsUserdata ? Instr.Aux & 65535 : Instr.Aux);
    }

    // Every instruction

    void CountWrites(const Instruction &Instr)
    {
        for (unsigned Register : WrittenRegisters(Instr, Proto))
        {
            const unsigned SymbolId = Function.WrittenSymbol(Register, Instr.Pc);
            Evidence.CountWrite(SymbolId);
            CountNumber(Instr, SymbolId);
        }
    }

    void Visit(const Instruction &Instr, unsigned Node)
    {
        switch (Instr.Op)
        {
        case Opcode::LoadConstant:
            if (const auto &Value = Proto.Constants.at(unsigned(Instr.D)); Value.Kind == ConstantKind::String)
                Texts[Written(Instr)] = &Value.Text;
            else
                Texts.erase(Written(Instr));
            break;
        case Opcode::Move:
            VisitCopy(Instr);
            break;
        case Opcode::GetImport:
            VisitImport(Instr);
            break;
        case Opcode::GetGlobal:
            Paths[Written(Instr)] = StringConstant(Instr.Aux);
            break;
        case Opcode::GetUpvalue:
            if (const auto Original = AsSymbol(Function.Upvalues.at(Instr.B).Value))
                Evidence.AddCopy(Written(Instr), *Original);
            break;
        case Opcode::SetUpvalue:
            if (const auto Target = AsSymbol(Function.Upvalues.at(Instr.B).Value))
            {
                Evidence.CountWrite(*Target);
                Evidence.AddAssignment(*Target, Read(Instr.A, Instr));
            }
            break;
        case Opcode::GetTableString:
        case Opcode::GetUserdataString:
            Members[Written(Instr)] = FieldName(Instr);
            Objects[Written(Instr)] = Read(Instr.B, Instr);
            Evidence.AddMember(Read(Instr.B, Instr), FieldName(Instr));
            break;
        case Opcode::SetTableString:
        case Opcode::SetUserdataString:
            VisitStore(Instr);
            break;
        case Opcode::GetTable:
            IndexKeys.insert(Read(Instr.C, Instr));
            Evidence.AddItem(Read(Instr.B, Instr), Written(Instr));
            Evidence.AddKey(Read(Instr.B, Instr), Read(Instr.C, Instr));
            break;
        case Opcode::SetTable:
            IndexKeys.insert(Read(Instr.C, Instr));
            Evidence.AddItem(Read(Instr.B, Instr), Read(Instr.A, Instr), true);
            Evidence.AddKey(Read(Instr.B, Instr), Read(Instr.C, Instr));
            break;
        case Opcode::NewTable:
        case Opcode::DuplicateTable:
            Evidence.AddTable(Written(Instr));
            break;
        case Opcode::NewClosure:
        case Opcode::DuplicateClosure:
            VisitClosure(Instr, Node);
            break;
        case Opcode::NameCall:
        case Opcode::NameCallUserdata:
            MethodCalls[Instr.A] = {FieldName(Instr), Read(Instr.B, Instr)};
            Evidence.AddMember(Read(Instr.B, Instr), FieldName(Instr));
            break;
        case Opcode::Call:
        case Opcode::CallFeedback:
            VisitCall(Instr);
            OpenRegister = Instr.C == 0 ? Instr.A : None;
            OpenResult = Instr.C == 0 ? Written(Instr) : None;
            break;
        case Opcode::GetVarargs:
            OpenRegister = OpenResult = None;
            break;
        case Opcode::Or:
        case Opcode::OrConstant:
            Evidence.AddAssignment(Written(Instr), Read(Instr.B, Instr));
            break;
        case Opcode::Subtract:
            VisitDifference(Instr);
            break;
        case Opcode::Return:
            VisitReturn(Instr);
            if (Instr.B == 2)
                Returned.insert(Read(Instr.A, Instr));
            else if (Instr.B != 1)
                ReturnsMore = true;
            break;
        default:
            break;
        }
    }

    void VisitCopy(const Instruction &Instr)
    {
        const unsigned Source = Read(Instr.B, Instr);
        const unsigned Target = Written(Instr);
        Evidence.AddCopy(Target, Source);
        const std::string Member = Members.contains(Source) ? Lookup(Members, Source) : Lookup(CopiedMembers, Source);
        if (Member.empty())
            CopiedMembers.erase(Target);
        else
            (Instr.IsRestoredArgument ? Members : CopiedMembers)[Target] = Member;
    }

    void VisitImport(const Instruction &Instr)
    {
        const std::string Path = Function.ImportText(Instr.Aux);
        const unsigned Target = Written(Instr);
        Paths[Target] = Path;
        const std::size_t Dot = Path.rfind('.');
        const std::string Last = Dot == std::string::npos ? Path : Path.substr(Dot + 1);
        Members[Target] = Last;
        if (!IsIdentifier(Last) || Path.starts_with("Enum.") || Path == "math.huge" || Last == "new" ||
            Last == "identity" || Last == "zero" || Last == "one")
            return;
        if (Function.Settings.InferMemberNames)
            Evidence.Suggest(Target, Last, Last == "Parent" ? NameSource::TypeOfValue : NameSource::Definition);
    }

    void VisitStore(const Instruction &Instr)
    {
        const std::string Field = FieldName(Instr);
        const unsigned Object = Read(Instr.B, Instr);
        const unsigned Value = Read(Instr.A, Instr);
        Evidence.AddCallback(Value, CallbackFieldParameters(Field));
        Evidence.AddMember(Object, Field);
        const std::string &ObjectName = Function.Program.Symbols[Object].OriginalName;
        if (ObjectName == "self" || ObjectName == "Self")
            Evidence.AddOwnMember(Field);
        if (!Function.Settings.InferMemberNames)
            return;

        const std::string Text = Lookup(Texts, Value);
        if (Field == "Name" && IsUsefulText(Text))
            Evidence.Suggest(Object, Text, NameSource::NameProperty);
        if (IsUsefulField(Field))
            Evidence.Suggest(Value, Field, IsRelationName(Field) ? NameSource::Relation : NameSource::Field);
        else if (IsRelationName(Field) && Field != "Parent")
            Evidence.Suggest(Value, Field, NameSource::Relation);
    }

    void VisitDifference(const Instruction &Instr)
    {
        if (!Clocks.contains(Read(Instr.B, Instr)) || !Function.Settings.InferCallNames)
            return;
        Evidence.AddTimeStart(Read(Instr.C, Instr));
        Evidence.Suggest(Written(Instr), "Elapsed", NameSource::Definition);
    }

    void VisitClosure(const Instruction &Instr, unsigned Node)
    {
        const unsigned PrototypeId = ClosureTranslator::CreatedPrototype(Instr, Proto);
        Evidence.AddFunction(Written(Instr), PrototypeId);
        if (Node + 1 >= Proto.Instructions.size())
            return;
        const auto &Next = Proto.Instructions[Node + 1];
        if (Next.Op == Opcode::SetTableString && Next.A == Instr.A)
            Evidence.AddMethod(FieldName(Next), Read(Next.B, Next), PrototypeId);
    }

    // Calls

    std::vector<unsigned> Arguments(const Instruction &Call, unsigned First) const
    {
        std::vector<unsigned> SymbolIds;
        const unsigned End = Call.B ? Call.A + Call.B : OpenRegister;
        for (unsigned Register = First; End != None && Register < End; ++Register)
            SymbolIds.push_back(Read(Register, Call));
        if (!Call.B && OpenResult != None)
            SymbolIds.push_back(OpenResult);
        for (unsigned SymbolId : SymbolIds)
            if (Members.contains(SymbolId) && !Paths.contains(SymbolId))
                Evidence.AddInlineMember(SymbolId);
        return SymbolIds;
    }

    static std::vector<unsigned> ResultsOf(const FunctionState &Function, const Instruction &Call)
    {
        std::vector<unsigned> SymbolIds;
        for (unsigned Index = 0; Index + 1 < Call.C; ++Index)
            SymbolIds.push_back(Function.WrittenSymbol(Call.A + Index, Call.Pc));
        return SymbolIds;
    }

    void VisitReturn(const Instruction &Instr)
    {
        std::vector<unsigned> SymbolIds;
        for (unsigned Index = 0; Index + 1 < Instr.B; ++Index)
            SymbolIds.push_back(Read(Instr.A + Index, Instr));
        if (!SymbolIds.empty())
            Evidence.AddReturn(Function.Id, std::move(SymbolIds));
    }

    void VisitCall(const Instruction &Call)
    {
        const auto Method = MethodCalls.find(Call.A);
        if (Method != MethodCalls.end())
        {
            VisitMethodCall(Call, Method->second);
            MethodCalls.erase(Method);
            return;
        }

        const unsigned Callee = Read(Call.A, Call);
        const std::string Path = Lookup(Paths, Callee);
        const auto Given = Arguments(Call, Call.A + 1);
        Evidence.AddCall(Callee, Given, ResultsOf(Function, Call));
        if (Path.empty() && !Lookup(Members, Callee).empty())
            Evidence.AddMethodCall(Lookup(Members, Callee), Objects.at(Callee), Given, ResultsOf(Function, Call));
        if (Path == "table.insert" && Given.size() > 1)
            Evidence.AddItem(Given[0], Given.back(), true);
        AddCallback(Call, FindCallbackArgument(Path, false));
        if (Call.C == 2 && IsClock(Path))
            Clocks.insert(Written(Call));

        std::size_t FunctionAt = None;
        if (Path == "task.spawn" || Path == "task.defer" || Path == "spawn" || Path == "pcall")
            FunctionAt = 0;
        else if (Path == "task.delay" || Path == "xpcall")
            FunctionAt = 1;
        const std::size_t FirstGiven = Path == "xpcall" || Path == "task.delay" ? 2 : 1;
        if (FunctionAt < Given.size() && FirstGiven < Given.size())
            Evidence.AddCall(Given[Path == "xpcall" ? 0 : FunctionAt],
                             {Given.begin() + std::ptrdiff_t(FirstGiven), Given.end()});
    }

    void VisitMethodCall(const Instruction &Call, const MethodCall &Method)
    {
        std::vector<unsigned> Given = Arguments(Call, Call.A + 2);
        const std::string Event = Lookup(Members, Method.Object);
        const bool IsConnect = Method.Name == "Connect" || Method.Name == "Once" || Method.Name == "connect" ||
                               Method.Name == "ConnectParallel";
        if (IsConnect && Given.size() == 1)
            Evidence.AddCallback(Given[0], EventParameters(Event));
        if (const std::string Tag = Lookup(Tags, Method.Object); IsConnect && Given.size() == 1 && !Tag.empty())
            Evidence.AddCallback(Given[0], Tag);
        const bool IsTagSignal = Method.Name == "GetInstanceAddedSignal" || Method.Name == "GetInstanceRemovedSignal";
        if (IsTagSignal && !Given.empty() && IsUsefulText(Lookup(Texts, Given[0])) && Call.C == 2)
            Tags[Written(Call)] = Lookup(Texts, Given[0]);
        if (Method.Name == "Wait" && Call.C > 1 && Function.Settings.InferCallNames)
        {
            const NameList Names = EventParameters(Event);
            for (unsigned Index = 0; Index < std::min<std::size_t>(Call.C - 1, Names.size()); ++Index)
                Evidence.Suggest(Function.WrittenSymbol(Call.A + Index, Call.Pc), std::string(Names[Index]),
                                 NameSource::Definition);
        }
        AddCallback(Call, FindCallbackArgument(Method.Name, true));

        const bool LooksForChild = Method.Name.starts_with("FindFirstChild") || Method.Name == "WaitForChild";
        if (LooksForChild && !Given.empty())
            if (const std::string Child = Lookup(Texts, Given[0]); !Child.empty())
                Evidence.AddMember(Method.Object, Child);

        if (LooksForChild && !Given.empty() && Call.C == 2 && Lookup(Texts, Given[0]).empty() &&
            Method.Name.find("Of") == std::string::npos && Method.Name.find("Which") == std::string::npos)
            Evidence.AddItem(Method.Object, Written(Call));

        Given.insert(Given.begin(), None);
        Evidence.AddMethodCall(Method.Name, Method.Object, std::move(Given), ResultsOf(Function, Call));
    }

    void AddCallback(const Instruction &Call, const CallbackArgument &Known)
    {
        const unsigned Register = Call.A + Known.Position + (Known.Parameters.empty() ? 0 : MethodOffset(Call));
        if (!Known.Parameters.empty() && Call.B && Register < Call.A + Call.B)
            Evidence.AddCallback(Read(Register, Call), Known.Parameters);
    }

    unsigned MethodOffset(const Instruction &Call) const
    {
        return MethodCalls.contains(Call.A) ? 1 : 0;
    }

    // Counting and adding up

    void CountNumber(const Instruction &Instr, unsigned SymbolId)
    {
        const bool IsSelfChange = (Instr.Op == Opcode::AddConstant || Instr.Op == Opcode::Add) &&
                                  Instr.B < Proto.StackSize && Read(Instr.B, Instr) == SymbolId;
        const bool IsZero = Instr.Op == Opcode::LoadNumber && Instr.D == 0;
        if (!IsZero && !IsSelfChange)
            return;
        auto &Known = Counters[SymbolId];
        ++Known.Writes;
        if (IsZero)
            Known.StartsAtZero = true;
        else if (IsSelfChange && Instr.Op == Opcode::AddConstant && Proto.Constants[Instr.C].Number == 1)
            Known.AddsOne = true;
        else
            Known.AddsMore = true;
    }

    void SuggestCounters()
    {
        for (const auto &[SymbolId, Known] : Counters)
        {
            if (!Known.StartsAtZero || Known.Writes != Evidence.WriteCount(SymbolId) ||
                !(Known.AddsOne || Known.AddsMore))
                continue;
            const bool IsIndex = Known.AddsOne && !Known.AddsMore && IndexKeys.contains(SymbolId);
            Evidence.Suggest(SymbolId, IsIndex ? "Index" : Known.AddsMore ? "Total" : "Count", NameSource::Counter);
        }
    }

    // Results of the function

    void SuggestReturned()
    {
        if (ReturnsMore || Returned.size() != 1 || !Function.Settings.InferCallNames)
            return;
        if (!Function.Program.Symbols[*Returned.begin()].IsParameter)
            Evidence.Suggest(*Returned.begin(), ProductName(Proto.Name), NameSource::Returned);
    }
};
}

bool IsRobloxObject(const FunctionState &Function, unsigned Parameter)
{
    const auto &Proto = Function.Proto;
    std::set<std::string_view> Members;
    for (const auto &Instr : Proto.Instructions)
        if (Instr.B == Parameter &&
            (Instr.Op == Opcode::GetTableString || Instr.Op == Opcode::NameCall || Instr.Op == Opcode::SetTableString))
            Members.insert(Proto.Constants.at(Instr.Aux).Text);
    return FindTypeByMembers([&](std::string_view Member) { return Members.contains(Member); }).Score >= CertainType;
}

void CollectNames(FunctionState &Function)
{
    NameCollector(Function).Run();
}
}
