#include "VariableRecovery.hpp"

#include "RegisterUse.hpp"

#include <algorithm>
#include <queue>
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
    struct Definition
    {
        unsigned Register;
        unsigned Value;
    };

    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;
    const ControlFlow &Flow;
    const unsigned Count;

    ValueGroups Groups;
    std::vector<unsigned> InitialValues;
    std::vector<Definition> Definitions;
    std::vector<std::size_t> DefinitionStarts;
    RegisterTable ValuesBefore;
    RegisterTable ValuesAfter;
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

    void FollowValues()
    {
        ValuesBefore = RegisterTable(Count, Proto.StackSize);
        ValuesAfter = RegisterTable(Count, Proto.StackSize);
        std::vector<bool> IsReached(Count);
        std::queue<unsigned> Pending;
        std::ranges::copy(InitialValues, ValuesBefore[0].begin());
        IsReached[0] = true;
        Pending.push(0);
        while (!Pending.empty())
        {
            unsigned Node = Pending.front();
            Pending.pop();
            const auto Values = ValuesAfter[Node];
            std::ranges::copy(ValuesBefore[Node], Values.begin());
            for (const auto &Written : DefinitionsAt(Node))
                Values[Written.Register] = Written.Value;

            for (unsigned Next : Flow.Successors[Node])
            {
                if (Next >= Count)
                    continue;
                if (!IsReached[Next])
                {
                    std::ranges::copy(Values, ValuesBefore[Next].begin());
                    IsReached[Next] = true;
                    Pending.push(Next);
                    continue;
                }
                for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
                    if (Flow.LiveIn[Next].test(Register))
                        Groups.Merge(ValuesBefore[Next][Register], Values[Register]);
            }
        }
    }

    template <typename Table>
    static unsigned CapturedItem(const Instruction &Instr, unsigned Register, const Table &Before, const Table &After,
                                 unsigned Node)
    {
        return (Register == Instr.A ? After : Before)[Node][Register];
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
                unsigned Value = CapturedItem(Proto.Instructions[Node], Register, ValuesBefore, ValuesAfter, Node);
                SharedValues.emplace(Value, Register);
                MergeWhileShared(Register, Value, Node, VisitedFor);
            }
    }

    void MergeWhileShared(unsigned Register, unsigned Value, unsigned Start, std::vector<unsigned> &VisitedFor)
    {
        std::vector<unsigned> Pending = Flow.Successors[Start];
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
            const unsigned Old = Groups.Find(ValuesBefore[Node][Written[0].Register]);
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
                    IsCopied[Groups.Find(CapturedItem(Instr, Taken.Index, ValuesBefore, ValuesAfter, Node))] = true;
            for (unsigned Register : ReadRegisters(Instr, Proto))
                if (Register < Proto.StackSize)
                {
                    const unsigned Value = ValuesBefore[Node][Register];
                    ++ReadCounts[Value];
                    TestCounts[Value] += Instr.Op == Opcode::JumpIf || Instr.Op == Opcode::JumpIfNot;
                    StoreCounts[Value] += Register == Instr.A && IsStore(Instr.Op);
                }
        }
    }

    bool IsUpdate(unsigned Start, unsigned Register, unsigned New)
    {
        const unsigned Old = ValuesBefore[Start][Register];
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
                const unsigned Value = ValuesBefore[Node][Read];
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
            unsigned Value = ValuesBefore[Start][Local.Register];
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
            unsigned &Known = GroupSymbols[Groups.Find(ValuesBefore[Start][Local.Register])];
            if (Known == None)
                Known = Function.LocalSymbols[Index];
        }

        Function.ReadSymbols = RegisterTable(Count, Proto.StackSize);
        Function.WriteSymbols = RegisterTable(Count, Proto.StackSize);
        const std::span<const unsigned> Unreached = InitialValues;
        for (unsigned Node = 0; Node < Count; ++Node)
        {
            const std::span<const unsigned> Before = Flow.IsReachable(Node) ? ValuesBefore[Node] : Unreached;
            const std::span<const unsigned> After = Flow.IsReachable(Node) ? ValuesAfter[Node] : Unreached;
            for (unsigned Register = 0; Register < Proto.StackSize; ++Register)
            {
                Function.ReadSymbols[Node][Register] = SymbolOf(Before[Register], Register);
                Function.WriteSymbols[Node][Register] = SymbolOf(After[Register], Register);
            }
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
                Function.DebugStarts.emplace(Function.ReadSymbols[Start][Local.Register], Local.StartPc);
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
                unsigned SymbolId = Function.ReadSymbols[Node][Register];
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
            unsigned SymbolId = CapturedItem(Proto.Instructions[Repeated.Node], Repeated.Register, Function.ReadSymbols,
                                             Function.WriteSymbols, Repeated.Node);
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
