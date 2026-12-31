#include "InlinedCalls.hpp"

#include "ClosureSites.hpp"
#include "CodeEditor.hpp"
#include "FunctionMatcher.hpp"
#include "RegisterUse.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>

namespace Astra
{
namespace
{
constexpr unsigned MaxHelperStack = 64;
constexpr unsigned MaxRegisters = 250;
constexpr unsigned MaxUpvalues = 200;
constexpr unsigned MinOperationsWithoutLines = 3;
constexpr unsigned MaxStartSteps = 12;
constexpr unsigned MaxFirstOperations = 32;

struct Helper
{
    unsigned Prototype = 0;
    std::set<std::size_t> FirstOperations;
    std::set<unsigned> Lines;
    unsigned QuietStart = 0;
    bool IsSilent = false;
};

struct HelperGroup
{
    std::vector<Helper> Helpers;
    std::unordered_map<std::size_t, std::vector<unsigned>> ByFirstOperation;
    std::vector<unsigned> Silent;

    void Add(Helper Added)
    {
        const auto Index = unsigned(Helpers.size());
        if (Added.IsSilent)
            Silent.push_back(Index);
        for (const auto Key : Added.FirstOperations)
            ByFirstOperation[Key].push_back(Index);
        Helpers.push_back(std::move(Added));
    }
};

struct PossibleStarts
{
    std::unordered_map<std::size_t, std::vector<unsigned>> Nodes;
    std::unordered_map<unsigned, std::vector<unsigned>> SilentNodes;
    std::set<unsigned> Lines;
};

struct FoundCall
{
    unsigned Helper = 0;
    InlinedCall Call;
    std::optional<unsigned> LastArgumentCall;
};

bool CanSkip(Opcode Kind)
{
    return (Kind >= Opcode::Add && Kind <= Opcode::Power) || Kind == Opcode::FloorDivide || Kind == Opcode::Negate ||
           Kind == Opcode::Length || Kind == Opcode::Concat || Kind == Opcode::JumpIf || Kind == Opcode::JumpIfEqual ||
           Kind == Opcode::JumpIfLess || Kind == Opcode::JumpIfLessEqual || Kind == Opcode::NumericForPrepare;
}

bool LoadsConstant(Opcode Kind)
{
    return Kind >= Opcode::LoadNil && Kind <= Opcode::LoadConstant;
}

// Finding inlined calls

class CallFinder
{
public:
    CallFinder(const Chunk &Parsed, std::size_t MaxCells, AnalysisBudget &Budget)
        : Parsed(Parsed), MaxCells(MaxCells), Budget(Budget), Flows(Parsed.Prototypes.size()),
          Sites(Parsed, [this](unsigned Prototype) -> const ControlFlow & { return FlowOf(Prototype); }),
          Constants(Parsed.Prototypes)
    {
        for (const auto &Proto : Parsed.Prototypes)
            Shared.push_back(SharedRegisters(Proto));
        for (unsigned Prototype = 0; Prototype < Parsed.Prototypes.size(); ++Prototype)
            if (CanBeInlined(Prototype))
                Groups[Sites.SiteOf(Prototype).Creator].Add(DescribeHelper(Prototype));
    }

    const ClosureSites &GetSites() const
    {
        return Sites;
    }

    std::vector<FoundCall> FindIn(unsigned Caller)
    {
        std::vector<FoundCall> Calls;
        const auto &Proto = Parsed.Prototypes[Caller];
        std::vector<const HelperGroup *> Usable;
        for (unsigned Ancestor : Sites.AncestorsOf(Caller))
            if (auto Found = Groups.find(Ancestor); Found != Groups.end())
                Usable.push_back(&Found->second);
        if (Usable.empty() || Proto.StackSize > MaxRegisters)
            return Calls;

        const auto Starts = FindStarts(Proto);
        for (const auto *Group : Usable)
            for (unsigned Index : FindCandidates(*Group, Starts))
                if (const auto &Candidate = Group->Helpers[Index];
                    Candidate.Prototype != Caller && HasSharedLine(Candidate, Starts.Lines))
                    FindCallsTo(Candidate, Caller, Starts, Calls);
        return WithoutOverlap(std::move(Calls));
    }

private:
    const Chunk &Parsed;
    const std::size_t MaxCells;
    AnalysisBudget &Budget;
    std::vector<std::unique_ptr<ControlFlow>> Flows;
    ClosureSites Sites;
    std::vector<RegisterSet> Shared;
    ConstantNumbers Constants;
    std::map<unsigned, HelperGroup> Groups;

    const ControlFlow &FlowOf(unsigned Prototype)
    {
        auto &Flow = Flows[Prototype];
        if (!Flow)
            Flow = std::make_unique<ControlFlow>(Parsed.Prototypes[Prototype], MaxCells, Budget);
        return *Flow;
    }

    bool CanBeInlined(unsigned Prototype) const
    {
        const auto &Proto = Parsed.Prototypes[Prototype];
        const auto &Site = Sites.SiteOf(Prototype);
        if (Site.Count != 1 || Proto.IsVararg || Proto.StackSize > MaxHelperStack || Shared[Prototype].any())
            return false;
        const auto &Creator = Parsed.Prototypes[Site.Creator];
        const unsigned Register = Creator.Instructions[Site.Node].A;
        return IsLocalFunction(Creator, Site.Node, Register) && !Shared[Site.Creator].test(Register);
    }

    static bool IsLocalFunction(const Prototype &Creator, unsigned Node, unsigned Register)
    {
        const auto &Code = Creator.Instructions;
        const auto &Store = Code[std::min<std::size_t>(Node + 1, Code.size() - 1)];
        const bool IsStored = (GeneralKind(Store.Op) == Opcode::SetTable && Store.A == Register) ||
                              (Store.Op == Opcode::NewClassMember && Store.C == Register);
        if (!IsStored)
            return true;
        for (unsigned Next = Node + 2; Next < Code.size() && !CreatesFunction(Code[Next].Op); ++Next)
            if (Overwrites(Code[Next], Creator, Register))
                return false;
        return Node + 2 < Code.size() && !Overwrites(Code[Node + 2], Creator, Register);
    }

    Helper DescribeHelper(unsigned Prototype) const
    {
        const auto &Proto = Parsed.Prototypes[Prototype];
        const auto &Code = Proto.Instructions;
        Helper Described{Prototype, {}, {Proto.Lines.begin(), Proto.Lines.end()}, 0, IsSilentFunction(Proto)};
        std::vector<std::pair<unsigned, unsigned>> Pending{{0, 0}};
        std::set<unsigned> Seen{0};
        auto Visit = [&](unsigned Node, unsigned QuietSteps)
        {
            if (Node < Code.size() && Seen.insert(Node).second)
                Pending.emplace_back(Node, QuietSteps);
        };
        while (!Pending.empty() && Described.FirstOperations.size() < MaxFirstOperations)
        {
            const auto [Node, QuietSteps] = Pending.back();
            Pending.pop_back();
            const auto &Instr = Code[Node];
            if (Instr.Op == Opcode::Return)
                continue;
            const bool IsSilent = IsQuiet(Instr.Op);
            if (!IsSilent)
            {
                Described.FirstOperations.insert(OperationKey(Instr, Proto));
                Described.QuietStart = std::max(Described.QuietStart, std::min(QuietSteps, MaxStartSteps));
                if (!CanSkip(GeneralKind(Instr.Op)))
                    continue;
            }
            const bool Jumps = Instr.JumpTarget() >= 0 && !IsFastCall(Instr.Op);
            const unsigned NextSteps = QuietSteps + (IsSilent ? 1 : 0);
            if (Jumps)
                Visit(TargetNode(Proto, Instr), NextSteps);
            if (!Jumps || !IsSilent)
                Visit(Node + 1, NextSteps);
        }
        return Described;
    }

    static PossibleStarts FindStarts(const Prototype &Proto)
    {
        PossibleStarts Starts;
        for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
        {
            const auto &Instr = Proto.Instructions[Node];
            if (!IsQuiet(Instr.Op))
                Starts.Nodes[OperationKey(Instr, Proto)].push_back(Node);
            else if (!Proto.Lines.empty())
                Starts.SilentNodes[Proto.Lines[Instr.Pc]].push_back(Node);
        }
        Starts.Lines = {Proto.Lines.begin(), Proto.Lines.end()};
        return Starts;
    }

    static std::vector<unsigned> FindCandidates(const HelperGroup &Group, const PossibleStarts &Starts)
    {
        std::vector<unsigned> Candidates = Group.Silent;
        for (const auto &[Key, Nodes] : Starts.Nodes)
            if (auto Found = Group.ByFirstOperation.find(Key); Found != Group.ByFirstOperation.end())
                Candidates.insert(Candidates.end(), Found->second.begin(), Found->second.end());
        std::ranges::sort(Candidates);
        const auto Repeated = std::ranges::unique(Candidates);
        Candidates.erase(Repeated.begin(), Repeated.end());
        return Candidates;
    }

    // Lines

    static bool HasSharedLine(const Helper &Candidate, const std::set<unsigned> &Lines)
    {
        if (Candidate.Lines.empty() || Lines.empty() || *Lines.begin() == 0)
            return true;
        const auto First = Lines.lower_bound(*Candidate.Lines.begin());
        return First != Lines.end() && *First <= *Candidate.Lines.rbegin();
    }

    bool HasLines(const Helper &Candidate, const Prototype &Caller) const
    {
        if (Candidate.Lines.empty() || Caller.Lines.empty())
            return false;
        return std::ranges::any_of(Caller.Lines,
                                   [&](unsigned Line) { return Line != 0 && !Candidate.Lines.contains(Line); });
    }

    bool HasHelperLine(const Helper &Candidate, const Prototype &Caller, unsigned Node) const
    {
        const unsigned Line = Caller.Lines.empty() ? 0 : Caller.Lines[Caller.Instructions[Node].Pc];
        return Line == 0 || Candidate.Lines.empty() || Candidate.Lines.contains(Line);
    }

    static bool HasOwnLine(const Helper &Candidate, const Prototype &Caller, const InlinedCall &Call)
    {
        for (unsigned Node = Call.First; Node < Call.End; ++Node)
            if (const unsigned Line = Caller.Lines[Caller.Instructions[Node].Pc];
                Line && Candidate.Lines.contains(Line))
                return true;
        return false;
    }

    // Matching

    bool IsReachableFrom(const Helper &Candidate, unsigned Caller, unsigned Node) const
    {
        const auto &Site = Sites.SiteOf(Candidate.Prototype);
        for (unsigned Ancestor : Sites.AncestorsOf(Caller))
        {
            if (Ancestor == Site.Creator)
                return Sites.IsVisible(Candidate.Prototype, Ancestor, Node);
            if (Parsed.Prototypes[Ancestor].UpvalueCount >= MaxUpvalues)
                return false;
            Node = Sites.SiteOf(Ancestor).Node;
        }
        return false;
    }

    void FindSilentCallsTo(const Helper &Candidate, unsigned Caller, const PossibleStarts &Starts,
                           std::vector<FoundCall> &Calls)
    {
        const auto &Proto = Parsed.Prototypes[Caller];
        std::set<unsigned> Nodes;
        for (unsigned Line : Candidate.Lines)
            if (auto Found = Starts.SilentNodes.find(Line); Line != 0 && Found != Starts.SilentNodes.end())
                Nodes.insert(Found->second.begin(), Found->second.end());
        if (Nodes.empty() || !HasLines(Candidate, Proto))
            return;
        unsigned End = 0;
        for (unsigned Node : Nodes)
        {
            Budget.Spend();
            if (Node < End || !FlowOf(Caller).IsReachable(Node) || !IsReachableFrom(Candidate, Caller, Node))
                continue;
            FunctionMatcher Matcher(Body{Parsed.Prototypes[Candidate.Prototype], FlowOf(Candidate.Prototype)},
                                    Body{Proto, FlowOf(Caller)}, Shared[Caller],
                                    Sites.FindUpvalues(Candidate.Prototype, Caller, Node), Constants, Budget);
            if (auto Call = Matcher.MatchAt(Node))
            {
                End = Call->End;
                AddCall(Candidate, Caller, std::move(*Call), Calls);
            }
        }
    }

    void FindCallsTo(const Helper &Candidate, unsigned Caller, const PossibleStarts &Starts,
                     std::vector<FoundCall> &Calls)
    {
        if (Candidate.IsSilent)
            return FindSilentCallsTo(Candidate, Caller, Starts, Calls);

        const auto &Proto = Parsed.Prototypes[Caller];
        const auto &HelperProto = Parsed.Prototypes[Candidate.Prototype];
        std::set<unsigned> Nodes;
        for (const auto Key : Candidate.FirstOperations)
            if (auto Found = Starts.Nodes.find(Key); Found != Starts.Nodes.end())
                Nodes.insert(Found->second.begin(), Found->second.end());
        if (Nodes.empty())
            return;
        const bool HasClearLines = HasLines(Candidate, Proto);
        std::optional<FunctionMatcher> Matcher;
        std::vector<UpvalueSource> Upvalues;
        for (unsigned Node : Nodes)
        {
            Budget.Spend();
            if (!HasHelperLine(Candidate, Proto, Node) || !FlowOf(Caller).IsReachable(Node) ||
                !IsReachableFrom(Candidate, Caller, Node))
                continue;
            auto Sources = Sites.FindUpvalues(Candidate.Prototype, Caller, Node);
            if (!Matcher || !IsSameSources(Sources, Upvalues))
            {
                Upvalues = Sources;
                Matcher.emplace(Body{HelperProto, FlowOf(Candidate.Prototype)}, Body{Proto, FlowOf(Caller)},
                                Shared[Caller], std::move(Sources), Constants, Budget);
            }
            for (unsigned Back = 0; Back <= MaxStartSteps && Back <= Node; ++Back)
            {
                const unsigned First = Node - Back;
                const Opcode Kind = Proto.Instructions[First].Op;
                const bool IsFoldedValue = LoadsConstant(Kind) && HasHelperLine(Candidate, Proto, First);
                if (Back && (!IsQuiet(Kind) || (Back > Candidate.QuietStart && !IsFoldedValue)))
                    break;
                auto Call = Matcher->MatchAt(First);
                if (!Call)
                    continue;
                while (Call->First > 0 && Proto.Instructions[Call->First - 1].Op == Opcode::LoadNil)
                {
                    auto Longer = Matcher->MatchAt(Call->First - 1);
                    if (!Longer || Longer->End != Call->End)
                        break;
                    Call = std::move(Longer);
                }
                if (HasClearLines ? HasOwnLine(Candidate, Proto, *Call)
                                  : Call->OperationCount >= MinOperationsWithoutLines)
                    if (IsReachableFrom(Candidate, Caller, Call->First))
                        AddCall(Candidate, Caller, std::move(*Call), Calls);
                break;
            }
        }
    }

    void AddCall(const Helper &Candidate, unsigned Caller, InlinedCall Call, std::vector<FoundCall> &Calls)
    {
        const auto LastArgumentCall = FindLastArgumentCall(Candidate, Caller, Call);
        Calls.push_back({Candidate.Prototype, std::move(Call), LastArgumentCall});
    }

    std::optional<unsigned> FindLastArgumentCall(const Helper &Candidate, unsigned Caller, const InlinedCall &Call)
    {
        const auto &Proto = Parsed.Prototypes[Caller];
        const bool IsFull = Call.Arguments.size() == Parsed.Prototypes[Candidate.Prototype].ParameterCount;
        if (!IsFull || Call.Arguments.empty() || Call.Arguments.back().Source != Argument::Kind::Register)
            return std::nullopt;
        const unsigned Register = Call.Arguments.back().Register;
        if (FlowOf(Caller).LiveIn[Call.End].test(Register) || Shared[Caller].test(Register))
            return std::nullopt;
        for (unsigned Node = Call.First; Node-- > 0;)
        {
            const auto &Before = Proto.Instructions[Node];
            if (GeneralKind(Before.Op) == Opcode::Call && Before.A == Register && Before.C == 2)
                return Node;
            const auto Reads = ReadRegisters(Before, Proto);
            const bool IsRead = std::ranges::find(Reads, Register) != Reads.end();
            if (!IsQuiet(Before.Op) || IsJump(Before.Op) || IsRead || Overwrites(Before, Proto, Register))
                break;
        }
        return std::nullopt;
    }

    static bool IsSameSources(const std::vector<UpvalueSource> &Left, const std::vector<UpvalueSource> &Right)
    {
        return std::ranges::equal(Left, Right, [](const UpvalueSource &First, const UpvalueSource &Second)
                                  { return First.Where == Second.Where && First.Index == Second.Index; });
    }

    static std::vector<FoundCall> WithoutOverlap(std::vector<FoundCall> Calls)
    {
        std::ranges::stable_sort(Calls, {}, [](const FoundCall &Found)
                                 { return std::pair(-int(Found.Call.End - Found.Call.First), Found.Helper); });
        std::vector<FoundCall> Kept;
        for (auto &Found : Calls)
            if (std::ranges::all_of(
                    Kept, [&](const FoundCall &Other)
                    { return Found.Call.End <= Other.Call.First || Other.Call.End <= Found.Call.First; }))
                Kept.push_back(std::move(Found));
        std::ranges::sort(Kept, {}, [](const FoundCall &Found) { return Found.Call.First; });
        return Kept;
    }
};

// Writing calls

class CallWriter
{
public:
    CallWriter(Chunk &Parsed, const ClosureSites &Sites) : Parsed(Parsed), Sites(Sites) {}

    void Write(unsigned Caller, const std::vector<FoundCall> &Calls)
    {
        auto &Proto = Parsed.Prototypes[Caller];
        Proto.UsesFirstParameter = UsesFirstParameterAsObject(Proto);
        const unsigned Base = Proto.StackSize;
        unsigned Largest = 0;
        std::vector<CodeChange> Changes;
        for (const auto &Found : Calls)
        {
            const auto Size = unsigned(std::max<std::size_t>(Found.Call.Arguments.size() + 1, Found.Call.ResultCount));
            if (Base + Size > MaxRegisters)
                continue;
            const auto Function = LoadFunction(Found.Helper, Caller, Base);
            if (!Function)
                continue;
            Largest = std::max(Largest, Size);
            if (Found.LastArgumentCall)
                Proto.Instructions[*Found.LastArgumentCall].HasOneResult = true;
            Changes.push_back(
                MakeCall(Proto, Found.Call, *Function, Base, AlwaysReturnsOne(Parsed.Prototypes[Found.Helper])));
            const unsigned Start = Proto.Instructions[Found.Call.First].Pc;
            const unsigned End = Proto.Instructions[Found.Call.End].Pc;
            std::erase_if(Proto.Locals, [&](const DebugLocal &Local)
                          { return Local.StartPc >= Start && Local.EndPc <= End && Local.StartPc < End; });
        }
        Proto.StackSize += Largest;
        Proto.AddedRegisters += Largest;
        Edits[Caller] = std::move(Changes);
    }

    void Finish()
    {
        for (const auto &[Prototype, Added] : NewCaptures)
        {
            const auto &Site = Sites.SiteOf(Prototype);
            NewInstruction Closure{Parsed.Prototypes[Site.Creator].Instructions[Site.Node], Site.Node};
            Closure.Instr.Captures.insert(Closure.Instr.Captures.end(), Added.begin(), Added.end());
            Closure.Instr.NextPc += unsigned(Added.size());
            Edits[Site.Creator].push_back({Site.Node, Site.Node + 1, {std::move(Closure)}});
        }
        for (auto &[Prototype, Changes] : Edits)
        {
            std::ranges::sort(Changes, {}, &CodeChange::First);
            ChangeCode(Parsed.Prototypes[Prototype], Changes);
        }
    }

private:
    Chunk &Parsed;
    const ClosureSites &Sites;
    std::map<unsigned, std::vector<CodeChange>> Edits;
    std::map<unsigned, std::vector<Capture>> NewCaptures;
    std::map<std::pair<unsigned, unsigned>, unsigned> KnownUpvalues;

    std::optional<Instruction> LoadFunction(unsigned Helper, unsigned Caller, unsigned Register)
    {
        const auto &Site = Sites.SiteOf(Helper);
        const unsigned Source = Parsed.Prototypes[Site.Creator].Instructions[Site.Node].A;
        if (Caller == Site.Creator)
            return MakeInstruction(Opcode::Move, Register, Source);
        const auto Upvalue = FindUpvalue(Helper, Caller, Source);
        return Upvalue ? std::optional(MakeInstruction(Opcode::GetUpvalue, Register, *Upvalue)) : std::nullopt;
    }

    std::optional<unsigned> FindUpvalue(unsigned Helper, unsigned Prototype, unsigned Source)
    {
        if (auto Known = KnownUpvalues.find({Helper, Prototype}); Known != KnownUpvalues.end())
            return Known->second;
        const auto &Site = Sites.SiteOf(Prototype);
        Capture Added{CaptureKind::Value, Source};
        const bool IsOverwritten = Parsed.Prototypes[Site.Creator].Instructions[Site.Node].A == Source;
        if (Site.Creator == Sites.SiteOf(Helper).Creator && IsOverwritten)
            return std::nullopt;
        if (Site.Creator != Sites.SiteOf(Helper).Creator)
        {
            const auto Outer = FindUpvalue(Helper, Site.Creator, Source);
            if (!Outer)
                return std::nullopt;
            Added = {CaptureKind::Upvalue, *Outer};
        }

        auto &Proto = Parsed.Prototypes[Prototype];
        const auto &Captures = Parsed.Prototypes[Site.Creator].Instructions[Site.Node].Captures;
        const auto Same = std::ranges::find_if(Captures, [&](const Capture &Old)
                                               { return Old.Kind == Added.Kind && Old.Index == Added.Index; });
        unsigned Upvalue = unsigned(Same - Captures.begin());
        if (Same == Captures.end())
        {
            if (Proto.UpvalueCount >= MaxUpvalues)
                return std::nullopt;
            Upvalue = Proto.UpvalueCount++;
            ++Proto.AddedUpvalues;
            NewCaptures[Prototype].push_back(Added);
            if (!Proto.UpvalueNames.empty() || Upvalue == 0)
                Proto.UpvalueNames.push_back(Parsed.Prototypes[Helper].Name);
        }
        KnownUpvalues[{Helper, Prototype}] = Upvalue;
        return Upvalue;
    }

    static bool AlwaysReturnsOne(const Prototype &Proto)
    {
        return std::ranges::all_of(Proto.Instructions,
                                   [](const Instruction &Instr) { return Instr.Op != Opcode::Return || Instr.B == 2; });
    }

    static CodeChange MakeCall(Prototype &Proto, const InlinedCall &Call, const Instruction &Function, unsigned Base,
                               bool HasOneResult)
    {
        CodeChange Change{Call.First, Call.End, {}};
        auto Add = [&](Instruction Instr)
        {
            Change.Code.push_back({std::move(Instr)});
        };
        Add(Function);
        for (unsigned Index = 0; Index < Call.Arguments.size(); ++Index)
        {
            const auto &Added = Call.Arguments[Index];
            const unsigned Register = Base + 1 + Index;
            if (Added.Source == Argument::Kind::Register)
            {
                Add(MakeInstruction(Opcode::Move, Register, Added.Register));
                Change.Code.back().Instr.IsRestoredArgument = true;
            }
            else
                Add(LoadValue(Proto, Register, Added.Value));
        }
        Add(MakeInstruction(Opcode::Call, Base, unsigned(Call.Arguments.size()) + 1, Call.ResultCount + 1));
        Change.Code.back().Instr.HasOneResult = HasOneResult;
        for (unsigned Index = 0; Index < Call.ResultCount; ++Index)
            if (Call.UsedResults.test(Index))
                Add(MakeInstruction(Opcode::Move, Call.FirstResult + Index, Base + Index));
        return Change;
    }
};
}

bool RestoreInlinedCalls(Chunk &Parsed, std::size_t MaxCells, AnalysisBudget &Budget)
{
    std::map<unsigned, std::vector<FoundCall>> Calls;
    CallFinder Finder(Parsed, MaxCells, Budget);
    for (unsigned Caller = 0; Caller < Parsed.Prototypes.size(); ++Caller)
        if (auto Found = Finder.FindIn(Caller); !Found.empty())
            Calls.emplace(Caller, std::move(Found));
    if (Calls.empty())
        return false;

    CallWriter Writer(Parsed, Finder.GetSites());
    for (const auto &[Caller, Found] : Calls)
        Writer.Write(Caller, Found);
    Writer.Finish();
    return true;
}
}
