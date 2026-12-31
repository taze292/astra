#include "VariableRecovery.hpp"

#include "RegisterUse.hpp"

#include <algorithm>
#include <span>

namespace Astra
{
namespace
{
// Values that belong to the same variable

class ValueGroups
{
public:
    unsigned Add()
    {
        Parents.push_back(unsigned(Parents.size()));
        return Parents.back();
    }

    std::size_t Size() const
    {
        return Parents.size();
    }

    unsigned Find(unsigned Value)
    {
        unsigned Root = Value;
        while (Parents[Root] != Root)
            Root = Parents[Root];
        while (Parents[Value] != Value)
        {
            unsigned Next = Parents[Value];
            Parents[Value] = Root;
            Value = Next;
        }
        return Root;
    }

    void Merge(unsigned Left, unsigned Right)
    {
        Left = Find(Left);
        Right = Find(Right);
        if (Left != Right)
            Parents[std::max(Left, Right)] = std::min(Left, Right);
    }

private:
    std::vector<unsigned> Parents;
};

// Finding the variables

class VariableRecovery
{
public:
    explicit VariableRecovery(FunctionState &Function)
        : Function(Function), Program(Function.Program), Proto(Function.Proto), Flow(Function.Flow),
          Count(unsigned(Function.Proto.Instructions.size()))
    {
    }

    void Run(const std::vector<RepeatedCapture> &RepeatedCaptures)
    {
        if (std::uint64_t(Count) * Proto.StackSize > Function.Settings.MaxAnalysisCells)
            throw Error("Function dataflow exceeds analysis limit");
        Program.Budget.Spend(std::size_t(Count) * Proto.StackSize * 3);

        NumberValues();
        FollowValues();
        MergeSharedValues();
        MergeUpdatedValues();
        if (Function.Settings.PreserveRegisters || Proto.IsSimplified)
            MergeDebugLocals();
        ChooseSymbols();
        FindDebugStarts();
        MarkSharedSymbols();
        if (Function.Settings.PreserveRegisters && Proto.Locals.empty())
            KeepLikelyLocals();
        FindOuterVariables(RepeatedCaptures);
    }

private:
    using Definition = RegisterHistory::Write;

    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;
    const ControlFlow &Flow;
    const unsigned Count;

    ValueGroups Groups;
    std::vector<unsigned> InitialValues;
    std::vector<Definition> Definitions;
    std::vector<std::size_t> DefinitionStarts;
    std::vector<unsigned> FirstSources;
    std::vector<unsigned> RowOf;
    std::vector<unsigned> Rows;
    unsigned RowCount = 0;
    std::vector<RegisterChange> Changes;
    std::vector<unsigned> ReachedStarts;
    RegisterHistory History;
    std::map<unsigned, unsigned> SharedValues;
    std::vector<unsigned> GroupSymbols;
    std::vector<unsigned> DefinedAt;
    std::vector<unsigned> ReadCounts;
    std::vector<unsigned> TestCounts;
    std::vector<unsigned> StoreCounts;
    std::vector<bool> IsCopied;

    void NumberValues()
    {
        for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
            InitialValues.push_back(Groups.Add());
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            DefinitionStarts.push_back(Definitions.size());
            for (unsigned Register : WrittenRegisters(Proto.Instructions[Node], Proto))
            {
                unsigned Value = Groups.Add();
                Definitions.push_back({Register, Value});
                if (Register < Proto.ParameterCount)
                    Groups.Merge(Value, InitialValues[Register]);
            }
        }
        DefinitionStarts.push_back(Definitions.size());
    }

    std::span<const Definition> DefinitionsAt(unsigned Node) const
    {
        const std::size_t Start = DefinitionStarts[Node];
        return std::span(Definitions).subspan(Start, DefinitionStarts[Node + 1] - Start);
    }

    // Following the values through the code

    static constexpr unsigned NoRow = None;

    void FollowValues()
    {
        FindFirstSources();
        FillRows();
        FindChanges();
    }

    void FindFirstSources()
    {
        FirstSources.assign(Count, None);
        RowOf.assign(Count, NoRow);
        std::vector<unsigned> Pending{0};
        Pending.reserve(Count);
        FirstSources[0] = 0;
        KeepRow(0);
        for (std::size_t Index = 0; Index < Pending.size(); ++Index)
        {
            const unsigned Node = Pending[Index];
            for (unsigned Next : Flow.Successors[Node])
            {
                if (Next >= Count)
                    continue;
                const bool IsFirst = FirstSources[Next] == None;
                if (IsFirst)
                {
                    FirstSources[Next] = Node;
                    Pending.push_back(Next);
                }
                if (!IsFirst || Next != Node + 1)
                    KeepRow(Next);
            }
        }
    }

    void KeepRow(unsigned Node)
    {
        if (RowOf[Node] == NoRow)
            RowOf[Node] = RowCount++;
    }

    std::span<unsigned> RowAt(unsigned Node)
    {
        return std::span(Rows).subspan(std::size_t(RowOf[Node]) * Proto.StackSize, Proto.StackSize);
    }

    void WriteDefinitions(unsigned Node, std::vector<unsigned> &Values) const
    {
        for (const auto &Written : DefinitionsAt(Node))
            Values[Written.Register] = Written.Value;
    }

    void FillRows()
    {
        Rows.resize(std::size_t(RowCount) * Proto.StackSize);
        std::ranges::copy(InitialValues, RowAt(0).begin());
        std::vector<unsigned> Pending{0};
        std::vector<unsigned> Values;
        while (!Pending.empty())
        {
            unsigned Node = Pending.back();
            Pending.pop_back();
            const auto Start = RowAt(Node);
            Values.assign(Start.begin(), Start.end());
            for (bool GoesOn = true; GoesOn; ++Node)
            {
                WriteDefinitions(Node, Values);
                GoesOn = false;
                for (unsigned Next : Flow.Successors[Node])
                {
                    if (Next >= Count || Next == 0 || FirstSources[Next] != Node)
                        continue;
                    if (RowOf[Next] != NoRow)
                        std::ranges::copy(Values, RowAt(Next).begin());
                    if (Next == Node + 1)
                        GoesOn = true;
                    else
                        Pending.push_back(Next);
                }
            }
        }
    }

    void FindChanges()
    {
        std::vector<unsigned> Known(Proto.StackSize, None);
        std::vector<unsigned> Values = InitialValues;
        auto Update = [&](unsigned Node, unsigned Register, unsigned Value)
        {
            if (Known[Register] == Value)
                return;
            Known[Register] = Value;
            Changes.push_back({Node, Register, Value});
        };
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            const bool IsReached = FirstSources[Node] != None;
            if (!IsReached || RowOf[Node] != NoRow)
            {
                const std::span<const unsigned> Row = IsReached ? RowAt(Node) : std::span(InitialValues);
                Values.assign(Row.begin(), Row.end());
                for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
                    Update(Node, Register, Values[Register]);
            }
            else
                for (const auto &Written : DefinitionsAt(Node - 1))
                    Update(Node, Written.Register, Written.Value);
            if (!IsReached)
                continue;
            WriteDefinitions(Node, Values);
            MergeIntoSuccessors(Node, Values);
        }
        Rows = {};
        auto Reached = ReachedDefinitions();
        History = RegisterHistory(Changes, std::move(Reached), std::move(ReachedStarts), Proto.StackSize);
    }

    void MergeIntoSuccessors(unsigned Node, const std::vector<unsigned> &Values)
    {
        for (unsigned Next : Flow.Successors[Node])
        {
            if (Next >= Count || RowOf[Next] == NoRow)
                continue;
            const auto Row = RowAt(Next);
            for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
                if (Row[Register] != Values[Register] && Flow.LiveIn[Next].test(Register))
                    Groups.Merge(Row[Register], Values[Register]);
        }
    }

    std::vector<Definition> ReachedDefinitions()
    {
        std::vector<Definition> Reached;
        Reached.reserve(Definitions.size());
        ReachedStarts.reserve(Count + std::size_t(1));
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            ReachedStarts.push_back(unsigned(Reached.size()));
            const auto Written = DefinitionsAt(Node);
            if (FirstSources[Node] != None)
                Reached.insert(Reached.end(), Written.begin(), Written.end());
        }
        ReachedStarts.push_back(unsigned(Reached.size()));
        return Reached;
    }

    static unsigned CapturedItem(const Instruction &Instr, unsigned Register, const RegisterHistory &Items,
                                 unsigned Node)
    {
        return Register == Instr.A ? Items.After(Node, Register) : Items.Before(Node, Register);
    }

    void MergeSharedValues()
    {
        std::set<unsigned> Registers = Function.SharedRegisters;
        Registers.insert(Function.BoxedRegisters.begin(), Function.BoxedRegisters.end());
        if (Registers.empty())
            return;
        std::vector<std::vector<unsigned>> CaptureNodes(Proto.StackSize);
        for (unsigned Node = 0; Node < Count; ++Node)
            if (Flow.IsReachable(Node))
                for (const auto &Taken : Proto.Instructions[Node].Captures)
                    if (Taken.Kind == CaptureKind::Reference)
                        CaptureNodes[Taken.Index].push_back(Node);

        std::vector<unsigned> VisitedFor(Count, None);
        for (unsigned Register : Registers)
            for (unsigned Node : CaptureNodes[Register])
            {
                unsigned Value = CapturedItem(Proto.Instructions[Node], Register, History, Node);
                SharedValues.emplace(Value, Register);
                MergeWhileShared(Register, Value, Node, VisitedFor);
            }
    }

    void MergeWhileShared(unsigned Register, unsigned Value, unsigned Start, std::vector<unsigned> &VisitedFor)
    {
        const auto First = Flow.Successors[Start];
        std::vector<unsigned> Pending(First.begin(), First.end());
        while (!Pending.empty())
        {
            unsigned Node = Pending.back();
            Pending.pop_back();
            if (Node >= Count || !Flow.IsReachable(Node))
                continue;
            if (VisitedFor[Node] != None && Groups.Find(VisitedFor[Node]) == Groups.Find(Value))
                continue;
            VisitedFor[Node] = Value;
            Program.Budget.Spend();

            const auto &Instr = Proto.Instructions[Node];
            if (Instr.Op == Opcode::CloseUpvalues && Register >= Instr.A)
                continue;
            for (const auto &Written : DefinitionsAt(Node))
                if (Written.Register == Register)
                    Groups.Merge(Value, Written.Value);
            Pending.insert(Pending.end(), Flow.Successors[Node].begin(), Flow.Successors[Node].end());
        }
    }

    // Variables that are changed from their own value

    static bool IsArithmetic(Opcode Op)
    {
        return (Op >= Opcode::Add && Op <= Opcode::PowerConstant) || Op == Opcode::FloorDivide ||
               Op == Opcode::FloorDivideConstant;
    }

    static bool IsStore(Opcode Op)
    {
        return Op == Opcode::SetTable || Op == Opcode::SetTableString || Op == Opcode::SetTableNumber ||
               Op == Opcode::SetUpvalue || Op == Opcode::SetGlobal || Op == Opcode::SetPrivateField ||
               Op == Opcode::SetUserdataString;
    }

    static bool ReadsTemporaries(Opcode Op)
    {
        return Op == Opcode::Call || Op == Opcode::CallFeedback || Op == Opcode::Concat;
    }

    void MergeUpdatedValues()
    {
        FindReads();
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            const auto Written = DefinitionsAt(Node);
            if (!Flow.IsReachable(Node) || Written.size() != 1 || Function.IsSharedOrBoxed(Written[0].Register))
                continue;
            const unsigned Old = Groups.Find(History.Before(Node, Written[0].Register));
            const unsigned New = Groups.Find(Written[0].Value);
            if (Old == New || IsCopied[Old] || IsCopied[New] || !IsUpdate(Node, Written[0].Register, Written[0].Value))
                continue;
            Groups.Merge(Old, New);
        }
    }

    void FindReads()
    {
        DefinedAt.assign(Groups.Size(), None);
        ReadCounts.assign(Groups.Size(), 0);
        TestCounts.assign(Groups.Size(), 0);
        StoreCounts.assign(Groups.Size(), 0);
        IsCopied.assign(Groups.Size(), false);
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            if (!Flow.IsReachable(Node))
                continue;
            const auto &Instr = Proto.Instructions[Node];
            for (const auto &Written : DefinitionsAt(Node))
                DefinedAt[Written.Value] = Node;
            for (const auto &Taken : Instr.Captures)
                if (Taken.Kind == CaptureKind::Value)
                    IsCopied[Groups.Find(CapturedItem(Instr, Taken.Index, History, Node))] = true;
            for (unsigned Register : ReadRegisters(Instr, Proto))
                if (Register < Proto.StackSize)
                {
                    const unsigned Value = History.Before(Node, Register);
                    ++ReadCounts[Value];
                    TestCounts[Value] += Instr.Op == Opcode::JumpIf || Instr.Op == Opcode::JumpIfNot;
                    StoreCounts[Value] += Register == Instr.A && IsStore(Instr.Op);
                }
        }
    }

    bool IsUpdate(unsigned Start, unsigned Register, unsigned New)
    {
        const unsigned Old = History.Before(Start, Register);
        const bool IsOnlyStored = ReadCounts[New] == 1 && StoreCounts[New] == 1;
        const bool IsUsedAgain = ReadCounts[Old] - TestCounts[Old] > 1;
        if (!IsUsedAgain && (IsOnlyStored || !IsArithmetic(Proto.Instructions[Start].Op)))
            return false;

        std::vector<unsigned> Pending{Start};
        while (!Pending.empty())
        {
            const unsigned Node = Pending.back();
            Pending.pop_back();
            Program.Budget.Spend();
            const auto &Instr = Proto.Instructions[Node];
            const bool HasTemporaries = ReadsTemporaries(Instr.Op) || (Node == Start && Instr.Op == Opcode::Move);
            for (unsigned Read : ReadRegisters(Instr, Proto))
            {
                if (Read < Register || Read >= Proto.StackSize)
                    continue;
                const unsigned Value = History.Before(Node, Read);
                if (Read == Register && Value == Old)
                    return true;
                if (Read > Register && HasTemporaries && ReadCounts[Value] == 1 && DefinedAt[Value] != None &&
                    DefinedAt[Value] < Node)
                    Pending.push_back(DefinedAt[Value]);
            }
        }
        return false;
    }

    unsigned FirstNodeFrom(unsigned Pc) const
    {
        auto Found = std::lower_bound(Proto.Instructions.begin(), Proto.Instructions.end(), Pc,
                                      [](const Instruction &Instr, unsigned Wanted) { return Instr.Pc < Wanted; });
        return unsigned(Found - Proto.Instructions.begin());
    }

    void MergeDebugLocals()
    {
        for (const auto &Local : Proto.Locals)
        {
            unsigned Start = FirstNodeFrom(Local.StartPc);
            if (Start == Count || Local.Register >= Proto.StackSize || !Flow.IsReachable(Start))
                continue;
            unsigned Value = History.Before(Start, Local.Register);
            for (unsigned Node = Start; Node < Count && Proto.Instructions[Node].Pc < Local.EndPc; ++Node)
                if (Flow.IsReachable(Node))
                    for (const auto &Written : DefinitionsAt(Node))
                        if (Written.Register == Local.Register)
                            Groups.Merge(Value, Written.Value);
        }
    }

    // Creating the symbols

    void ChooseSymbols()
    {
        GroupSymbols.assign(Groups.Size(), None);
        for (unsigned Register = 0; Register < Proto.ParameterCount; ++Register)
            GroupSymbols[Groups.Find(InitialValues[Register])] = Function.Registers[Register];

        for (unsigned Index = 0; Index < Proto.Locals.size(); ++Index)
        {
            const auto &Local = Proto.Locals[Index];
            unsigned Start = FirstNodeFrom(Local.StartPc);
            if (Start == Count || !Flow.IsReachable(Start))
                continue;
            unsigned &Known = GroupSymbols[Groups.Find(History.Before(Start, Local.Register))];
            if (Known == None)
                Known = Function.LocalSymbols[Index];
        }

        AddSymbolsInOrder();
        Changes = {};
        History.Replace([&](unsigned Register, unsigned Value) { return SymbolOf(Value, Register); });
        Function.Symbols = std::move(History);
    }

    void AddSymbolsInOrder()
    {
        std::size_t Change = 0;
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            auto AddChangesUntil = [&](unsigned Register)
            {
                for (; Change < Changes.size() && Changes[Change].Node == Node && Changes[Change].Register <= Register;
                     ++Change)
                    SymbolOf(Changes[Change].Value, Changes[Change].Register);
            };
            for (const auto &Written : History.WritesAt(Node))
            {
                AddChangesUntil(Written.Register);
                SymbolOf(Written.Value, Written.Register);
            }
            AddChangesUntil(Proto.StackSize);
        }
    }

    unsigned SymbolOf(unsigned Value, unsigned Register)
    {
        unsigned &Known = GroupSymbols[Groups.Find(Value)];
        if (Known == None)
            Known = Program.AddSymbol("Value" + std::to_string(Register + 1), Function.Id);
        return Known;
    }

    void FindDebugStarts()
    {
        for (const auto &Local : Proto.Locals)
        {
            unsigned Start = FirstNodeFrom(Local.StartPc);
            if (Start < Count && Local.Register < Proto.StackSize)
                Function.DebugStarts.emplace(Function.Symbols.Before(Start, Local.Register), Local.StartPc);
        }
    }

    void MarkSharedSymbols()
    {
        for (const auto &[Value, Register] : SharedValues)
        {
            const unsigned SymbolId = GroupSymbols[Groups.Find(Value)];
            auto &Shared = Program.Symbols[SymbolId];
            Shared.MustKeep = true;
            Shared.IsBoxed = Function.BoxedRegisters.contains(Register);
            Shared.IsShared = !Shared.IsBoxed;
            Function.SharedSymbols.insert(SymbolId);
        }
    }

    void KeepLikelyLocals()
    {
        std::unordered_map<unsigned, unsigned> ReadCounts;
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            const auto &Instr = Proto.Instructions[Node];
            if (!Flow.IsReachable(Node) || IsLoopInstruction(Instr.Op))
                continue;
            auto Written = WrittenRegisters(Instr, Proto);
            unsigned Lowest = Written.empty() ? 0 : Written.front();
            for (unsigned Register : ReadRegisters(Instr, Proto))
            {
                if (Register >= Proto.StackSize)
                    continue;
                unsigned SymbolId = Function.Symbols.Before(Node, Register);
                auto &Variable = Program.Symbols[SymbolId];
                if (Variable.IsParameter || Variable.IsBoxed)
                    continue;
                if (++ReadCounts[SymbolId] > 1 || Lowest > Register)
                    Variable.MustKeep = true;
            }
        }
    }

    void FindOuterVariables(const std::vector<RepeatedCapture> &RepeatedCaptures)
    {
        std::map<unsigned, std::set<unsigned>> Found;
        for (const auto &Repeated : RepeatedCaptures)
        {
            if (!Flow.IsReachable(Repeated.Node))
                continue;
            unsigned SymbolId =
                CapturedItem(Proto.Instructions[Repeated.Node], Repeated.Register, Function.Symbols, Repeated.Node);
            for (unsigned LoopStart : Repeated.LoopStarts)
                Found[Proto.Instructions[LoopStart].Pc].insert(SymbolId);
        }
        for (const auto &[Pc, SymbolIds] : Found)
            Function.OuterVariables[Pc].assign(SymbolIds.begin(), SymbolIds.end());
    }
};
}

void RecoverVariables(FunctionState &Function, const std::vector<RepeatedCapture> &RepeatedCaptures)
{
    VariableRecovery(Function).Run(RepeatedCaptures);
}
}
