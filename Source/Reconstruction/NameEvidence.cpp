#include "NameEvidence.hpp"

#include "Identifiers.hpp"
#include "ProgramState.hpp"
#include "Words.hpp"

#include <algorithm>
#include <iterator>
#include <numeric>

namespace Astra
{
// Collecting

void NameEvidence::Suggest(unsigned SymbolId, const std::string &Name, NameSource Source)
{
    if (!Name.empty())
        Facts.push_back({SymbolId, Name, Source});
}

void NameEvidence::CountWrite(unsigned SymbolId)
{
    if (SymbolId >= WriteCounts.size())
        WriteCounts.resize(std::max<std::size_t>(SymbolId + 1, WriteCounts.size() * 2));
    ++WriteCounts[SymbolId];
}

unsigned NameEvidence::WriteCount(unsigned SymbolId) const
{
    return SymbolId < WriteCounts.size() ? WriteCounts[SymbolId] : 0;
}

void NameEvidence::AddCopy(unsigned Copy, unsigned Original)
{
    Copies.push_back({Original, Copy});
}

void NameEvidence::AddAssignment(unsigned Target, unsigned Value)
{
    Assignments.push_back({Value, Target});
}

void NameEvidence::AddItem(unsigned List, unsigned Item, bool IsStored)
{
    (IsStored ? StoredItems : Items).push_back({List, Item});
}

void NameEvidence::AddKey(unsigned Table, unsigned Key)
{
    Keys.push_back({Table, Key});
}

void NameEvidence::AddInlineMember(unsigned SymbolId)
{
    InlineMembers.insert(SymbolId);
}

void NameEvidence::AddMember(unsigned SymbolId, const std::string &Member)
{
    Members[SymbolId].insert(Member);
}

void NameEvidence::AddOwnMember(const std::string &Member)
{
    OwnMembers.insert(Member);
}

void NameEvidence::AddParameters(unsigned PrototypeId, const std::vector<unsigned> &SymbolIds)
{
    const auto [Known, IsFirst] = Parameters.emplace(PrototypeId, SymbolIds);
    for (std::size_t Index = 0; !IsFirst && Index < std::min(SymbolIds.size(), Known->second.size()); ++Index)
        AddCopy(SymbolIds[Index], Known->second[Index]);
}

void NameEvidence::AddFunction(unsigned SymbolId, unsigned PrototypeId)
{
    Functions[SymbolId] = PrototypeId;
}

void NameEvidence::AddTable(unsigned SymbolId)
{
    Tables.insert(SymbolId);
}

void NameEvidence::AddMethod(const std::string &Name, unsigned Object, unsigned PrototypeId)
{
    Methods[Name].push_back({Object, PrototypeId});
    OwnMembers.insert(Name);
    AddFunctionName(PrototypeId, Name);
}

void NameEvidence::AddFunctionName(unsigned PrototypeId, const std::string &Name)
{
    if (!Name.empty())
        FunctionNames[PrototypeId] = Name;
}

void NameEvidence::AddTimeStart(unsigned SymbolId)
{
    TimeStarts.insert(SymbolId);
}

void NameEvidence::AddReturn(unsigned PrototypeId, std::vector<unsigned> SymbolIds)
{
    Returns[PrototypeId].push_back(std::move(SymbolIds));
}

void NameEvidence::AddCall(unsigned Function, std::vector<unsigned> Arguments, std::vector<unsigned> Results)
{
    Calls.push_back({Function, {}, None, std::move(Arguments), std::move(Results)});
}

void NameEvidence::AddMethodCall(const std::string &Name, unsigned Object, std::vector<unsigned> Arguments,
                                 std::vector<unsigned> Results)
{
    Calls.push_back({None, Name, Object, std::move(Arguments), std::move(Results)});
}

void NameEvidence::AddCallback(unsigned Function, NameList ParameterNames)
{
    if (!ParameterNames.empty())
        Callbacks.push_back({Function, {ParameterNames.begin(), ParameterNames.end()}});
}

void NameEvidence::AddCallback(unsigned Function, const std::string &Parameter)
{
    Callbacks.push_back({Function, {Parameter}});
}

// Choosing the best names

class NameResolver
{
public:
    NameResolver(NameEvidence &Evidence, ProgramState &Program) : Evidence(Evidence), Program(Program) {}

    void Run()
    {
        const std::size_t Count = Program.Symbols.size();
        Parents.resize(Count);
        std::iota(Parents.begin(), Parents.end(), 0u);
        Names.resize(Count);
        IsSnapshot.resize(Count);
        CanChange.resize(Count);
        JoinCopies();
        for (const auto &[SymbolId, PrototypeId] : Evidence.Functions)
            if (WriteCount(SymbolId) <= 1)
                FunctionsByRoot[Find(SymbolId)] = PrototypeId;
        for (unsigned SymbolId = 0; SymbolId < Count; ++SymbolId)
            CanChange[SymbolId] = CanRename(Program.Symbols[SymbolId]);

        AddKnownNames();
        AddCallbacks();
        AddFacts();
        AddTypes();
        AddSetters();
        for (unsigned Round = 0; Round < MaxRounds; ++Round)
            if (!FollowLinks())
                break;
        NameTimes();
        NameNewValues();
        for (unsigned SymbolId = 0; SymbolId < Count; ++SymbolId)
            Rename(SymbolId);
    }

private:
    static constexpr unsigned MaxRounds = 6;

    struct Choice
    {
        std::string Name;
        NameSource Source = NameSource::None;
    };

    using Suggestions = std::map<std::pair<unsigned, NameSource>, std::set<std::string>>;

    NameEvidence &Evidence;
    ProgramState &Program;
    std::vector<unsigned> Parents;
    std::vector<Choice> Names;
    std::vector<bool> IsSnapshot;
    std::vector<bool> CanChange;
    std::map<unsigned, unsigned> FunctionsByRoot;

    unsigned Find(unsigned SymbolId)
    {
        while (Parents[SymbolId] != SymbolId)
            SymbolId = Parents[SymbolId] = Parents[Parents[SymbolId]];
        return SymbolId;
    }

    unsigned WriteCount(unsigned SymbolId) const
    {
        return Evidence.WriteCount(SymbolId);
    }

    void JoinCopies()
    {
        for (const auto &[Original, Copy] : Evidence.Copies)
        {
            if (WriteCount(Copy) > 1 || Find(Copy) == Find(Original))
                continue;
            IsSnapshot[Copy] =
                WriteCount(Original) > 1 && Program.Symbols[Copy].Owner == Program.Symbols[Original].Owner;
            Parents[Find(Copy)] = Find(Original);
        }
    }

    static bool CanRename(const Symbol &Variable)
    {
        const std::string &Name = Variable.OriginalName;
        return !Variable.IsDebugName && !Variable.KeepSpelling && !Variable.IsSelf && !Variable.IsClass &&
               Name != "Self" && Name != "self";
    }

    static bool IsUnnamed(const Symbol &Variable)
    {
        const std::string &Name = Variable.OriginalName;
        return HasNoName(Variable) ||
               (Variable.IsParameter && (Name == "Value" || Name == "Key" || IsNumberedName(Name, "Argument") ||
                                         IsNumberedName(Name, "Value")));
    }

    bool CanImprove(unsigned SymbolId, NameSource Source)
    {
        return Source > Names[Find(SymbolId)].Source;
    }

    bool Choose(unsigned SymbolId, const std::string &Name, NameSource Source)
    {
        auto &Known = Names[Find(SymbolId)];
        if (Name.empty() || Source <= Known.Source)
            return false;
        Known = {Name, Source};
        return true;
    }

    // Names from one place

    void AddKnownNames()
    {
        std::set<unsigned> HasDefinition;
        for (const auto &Known : Evidence.Facts)
            if (Known.Source == NameSource::Definition || Known.Source == NameSource::TypeOfValue ||
                Known.Name == Program.Symbols[Known.SymbolId].OriginalName)
                HasDefinition.insert(Known.SymbolId);
        for (unsigned SymbolId = 0; SymbolId < Program.Symbols.size(); ++SymbolId)
        {
            const auto &Variable = Program.Symbols[SymbolId];
            if (HasDefinition.contains(SymbolId) && CanChange[SymbolId])
                continue;
            if (!CanChange[SymbolId])
                Choose(SymbolId, Variable.OriginalName, NameSource::Callback);
            else if (!IsUnnamed(Variable))
                Choose(SymbolId, Variable.OriginalName, NameSource::Definition);
        }
    }

    unsigned FindFunction(unsigned Function)
    {
        if (auto Known = Evidence.Functions.find(Function); Known != Evidence.Functions.end())
            return Known->second;
        auto Known = FunctionsByRoot.find(Find(Function));
        return Known == FunctionsByRoot.end() ? None : Known->second;
    }

    const std::vector<unsigned> *FindParameters(unsigned Function)
    {
        return ParametersOf(FindFunction(Function));
    }

    const std::vector<unsigned> *ParametersOf(unsigned PrototypeId) const
    {
        auto Found = Evidence.Parameters.find(PrototypeId);
        return Found == Evidence.Parameters.end() ? nullptr : &Found->second;
    }

    unsigned FindMethod(const std::string &Name, unsigned Object)
    {
        const auto Known = Evidence.Methods.find(Name);
        if (Known == Evidence.Methods.end() || Known->second.size() != 1)
            return None;
        const auto &Method = Known->second.front();
        const std::string &ObjectName = Program.Symbols[Find(Object)].OriginalName;
        const bool IsSelf = ObjectName == "self" || ObjectName == "Self";
        return IsSelf || Find(Object) == Find(Method.Object) ? Method.PrototypeId : None;
    }

    void AddCallbacks()
    {
        for (const auto &Known : Evidence.Callbacks)
            if (const auto *Parameters = FindParameters(Known.Function))
                for (std::size_t Index = 0; Index < std::min(Parameters->size(), Known.Parameters.size()); ++Index)
                    Choose((*Parameters)[Index], Known.Parameters[Index], NameSource::Callback);
    }

    void AddFacts()
    {
        Suggestions Found;
        for (const auto &Known : Evidence.Facts)
            Found[{Find(Known.SymbolId), Known.Source}].insert(Known.Name);
        ChooseFrom(Found);
    }

    void AddTypes()
    {
        if (!Program.Settings.InferMemberNames)
            return;
        std::map<unsigned, std::set<std::string>> MembersByRoot;
        for (const auto &[SymbolId, Members] : Evidence.Members)
            MembersByRoot[Find(SymbolId)].insert(Members.begin(), Members.end());
        std::set<unsigned> TableRoots;
        for (unsigned SymbolId : Evidence.Tables)
            TableRoots.insert(Find(SymbolId));
        for (const auto &[Root, Members] : MembersByRoot)
        {
            if (TableRoots.contains(Root))
                continue;
            const RobloxType Type = FindTypeByMembers(
                [&](std::string_view Member)
                {
                    const std::string Name(Member);
                    return Members.contains(Name) && !Evidence.OwnMembers.contains(Name);
                });
            if (Type.Score >= LikelyType)
                Choose(Root, std::string(Type.Name), NameSource::Members);
        }
    }

    void AddSetters()
    {
        for (const auto &[PrototypeId, Name] : Evidence.FunctionNames)
        {
            const auto *Parameters = ParametersOf(PrototypeId);
            if (!Parameters)
                continue;
            std::vector<unsigned> Changeable;
            std::ranges::copy_if(*Parameters, std::back_inserter(Changeable),
                                 [&](unsigned Id) { return CanChange[Id]; });
            if (Changeable.size() == 1)
                Choose(Changeable[0], SetterTarget(Name), NameSource::Setter);
        }
    }

    void NameTimes()
    {
        std::set<unsigned> Starts;
        for (unsigned SymbolId : Evidence.TimeStarts)
            Starts.insert(Find(SymbolId));
        for (const auto &[Value, Target] : Evidence.Assignments)
            if (Names[Find(Value)].Name == "Now" && Starts.contains(Find(Target)))
                Choose(Target, "Now", NameSource::AssignedValue);
        for (unsigned Root : Starts)
            if (auto &Known = Names[Root]; Known.Name == "Now")
                Known.Name = WriteCount(Root) > 1 ? "LastTime" : "StartTime";
    }

    void NameNewValues()
    {
        for (const auto &[Value, Target] : Evidence.Assignments)
        {
            auto &Known = Names[Find(Value)];
            const bool IsNewValue = Program.Symbols[Find(Value)].IsParameter && CanChange[Find(Value)] &&
                                    Program.Symbols[Find(Value)].Owner != Program.Symbols[Find(Target)].Owner;
            if (IsNewValue && !Known.Name.empty() && Known.Name == Names[Find(Target)].Name)
                Known.Name = "New" + ToPascalCase(Known.Name);
        }
    }

    // Names that several places agree on

    static std::string Agree(const std::set<std::string> &Suggested, NameSource Source)
    {
        std::map<std::string, std::string> Different;
        for (const auto &Name : Suggested)
            Different.emplace(ToPascalCase(Name), Name);
        if (Different.size() == 1)
            return Different.begin()->second;
        if (Source != NameSource::Definition && Source != NameSource::Field)
            return {};
        std::string Common = Different.begin()->first;
        for (const auto &[Name, Spelling] : Different)
            Common = CommonEnding(Common, Name);
        while (!Common.empty() && IsDigit(Common.back()))
            Common.pop_back();
        return Common;
    }

    bool ChooseFrom(const Suggestions &Found)
    {
        bool HasChanged = false;
        for (auto Current = Found.rbegin(); Current != Found.rend(); ++Current)
        {
            const auto [Root, Source] = Current->first;
            HasChanged |= Choose(Root, Agree(Current->second, Source), Source);
        }
        return HasChanged;
    }

    // Names from other variables

    bool FollowLinks()
    {
        Suggestions Found;
        std::map<std::pair<unsigned, std::string>, unsigned> InlineCounts;
        auto Offer = [&](unsigned From, unsigned To, NameSource Source)
        {
            const std::string &Name = Names[Find(From)].Name;
            if (!Name.empty() && CanImprove(To, Source) && !IsVagueName(ToPascalCase(Name)) && Find(From) != Find(To))
                Found[{Find(To), Source}].insert(Name);
        };

        for (const auto &Call : Evidence.Calls)
        {
            if (TakesStoreKey(Call.Method) && Call.Arguments.size() > 1 &&
                Names[Find(Call.Object)].Name != "HttpService")
                Found[{Find(Call.Arguments[1]), NameSource::UsedAsParameter}].insert("Key");
            const unsigned Function =
                Call.Method.empty() ? FindFunction(Call.Function) : FindMethod(Call.Method, Call.Object);
            if (auto Known = Evidence.Returns.find(Function); Known != Evidence.Returns.end())
                for (const auto &Values : Known->second)
                    for (std::size_t Index = 0; Index < std::min(Values.size(), Call.Results.size()); ++Index)
                        Offer(Values[Index], Call.Results[Index], NameSource::ReturnedValue);
            const auto *Parameters = ParametersOf(Function);
            if (!Parameters)
                continue;
            for (std::size_t Index = 0; Index < std::min(Parameters->size(), Call.Arguments.size()); ++Index)
                if (Call.Arguments[Index] != None)
                {
                    if (IsClearArgument(Call.Arguments[Index], (*Parameters)[Index], InlineCounts))
                        Offer(Call.Arguments[Index], (*Parameters)[Index], NameSource::PassedArgument);
                    Offer((*Parameters)[Index], Call.Arguments[Index], NameSource::UsedAsParameter);
                }
        }
        for (const auto &[Value, Target] : Evidence.Assignments)
            Offer(Value, Target,
                  Names[Find(Value)].Source == NameSource::Setter ? NameSource::Setter : NameSource::AssignedValue);
        OfferItems(Evidence.Items, NameSource::Items, Found);
        OfferItems(Evidence.StoredItems, NameSource::StoredItems, Found);
        OfferKeys(Found);
        return ChooseFrom(Found);
    }

    void OfferItems(const std::vector<NameEvidence::Link> &Links, NameSource Source, Suggestions &Found)
    {
        for (const auto &[List, Item] : Links)
        {
            const bool IsNamedList = Names[Find(List)].Source > NameSource::StoredItems;
            const NameSource ItemSource = IsNamedList ? NameSource::ItemOfList : NameSource::Items;
            const std::string Plural = CanImprove(List, Source) ? PluralName(Names[Find(Item)].Name) : std::string();
            const std::string Singular =
                CanImprove(Item, ItemSource) ? SingularName(Names[Find(List)].Name) : std::string();
            if (!Plural.empty() && !IsVagueName(ToPascalCase(Names[Find(Item)].Name)))
                Found[{Find(List), Source}].insert(Plural);
            if (!Singular.empty())
                Found[{Find(Item), ItemSource}].insert(Singular);
        }
    }

    bool IsClearArgument(unsigned Argument, unsigned Parameter,
                         std::map<std::pair<unsigned, std::string>, unsigned> &InlineCounts)
    {
        const std::string &Name = Names[Find(Argument)].Name;
        if (!Evidence.InlineMembers.contains(Argument) || IsCommonProperty(Name))
            return true;
        return ++InlineCounts[{Find(Parameter), Name}] > 1;
    }

    void OfferKeys(Suggestions &Found)
    {
        std::map<unsigned, std::set<std::string>> KeyNames;
        for (const auto &[Table, Key] : Evidence.Keys)
            if (const auto &Name = Names[Find(Key)].Name; !Name.empty())
                KeyNames[Find(Table)].insert(Name);
        for (const auto &[Table, Key] : Evidence.Keys)
            if (!CanImprove(Key, NameSource::Items))
                continue;
            else if (const auto &Known = KeyNames[Find(Table)];
                     Known.size() == 1 && !IsVagueName(ToPascalCase(*Known.begin())))
                Found[{Find(Key), NameSource::Items}].insert(*Known.begin());
    }

    // Using the names

    void Rename(unsigned SymbolId)
    {
        const auto &Variable = Program.Symbols[SymbolId];
        if (!CanChange[SymbolId])
            return;
        const auto &Best = Names[Find(SymbolId)];
        const bool HasName = !Best.Name.empty() && !(IsSnapshot[SymbolId] && IsUnnamed(Variable));
        if (HasName && Best.Name != Variable.OriginalName)
            Program.SetName(SymbolId, Best.Name);
        else if (!HasName && !IsUnnamed(Variable))
            Program.SetName(SymbolId, "Value1");
    }
};

void NameEvidence::ApplyTo(ProgramState &Program)
{
    if (Program.Settings.Naming == VariableNaming::Inferred)
        NameResolver(*this, Program).Run();
}
}
