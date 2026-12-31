#include "ExportGraph.hpp"

#include "Identifiers.hpp"
#include "Literals.hpp"
#include "RegisterUse.hpp"

namespace Astra
{
namespace
{
constexpr unsigned MaxWork = 200000;
constexpr unsigned MaxDepth = 48;
constexpr unsigned MaxPathLength = 8;
constexpr unsigned NoSymbol = ~0u;
const std::string AnyKey = "*";

std::string FieldAccess(const std::string &Key)
{
    std::string Name = Key.substr(1);
    if (Key.starts_with('n'))
        return "[" + Name + "]";
    if (IsIdentifier(Name))
        return "." + Name;
    return "[" + QuoteString(Name) + "]";
}
}

// Adding values

ExportGraph::Value ExportGraph::MakeValue(ValueKind Kind, unsigned Id, std::string Key, std::vector<Value> Inputs)
{
    return std::make_shared<ValueNode>(ValueNode{Kind, Id, std::move(Key), std::move(Inputs)});
}

bool ExportGraph::IsSameValue(const Value &Left, const Value &Right)
{
    return Left && Right && Left->Kind != ValueKind::Unknown && Left->Kind == Right->Kind && Left->Id == Right->Id &&
           Left->Key == Right->Key;
}

ExportGraph::Value ExportGraph::MakeConstant(const Prototype &Proto, unsigned Index)
{
    const auto &Content = Proto.Constants.at(Index);
    switch (Content.Kind)
    {
    case ConstantKind::String:
        return MakeValue(ValueKind::Literal, 0, "s" + Content.Text);
    case ConstantKind::Number:
        return MakeValue(ValueKind::Literal, 0, "n" + FormatNumber(Content.Number));
    case ConstantKind::Table:
    case ConstantKind::TableWithConstants:
        return MakeValue(ValueKind::Table, ++TableCount);
    case ConstantKind::Import:
        if ((Content.Index >> 30) == 1)
            return MakeValue(ValueKind::Global, 0, Proto.Constants[(Content.Index >> 20) & 1023].Text);
        return MakeValue(ValueKind::Unknown);
    default:
        return MakeValue(ValueKind::Unknown);
    }
}

void ExportGraph::Define(unsigned SymbolId, Value Content, unsigned Frame, unsigned Pc)
{
    auto [Found, IsNew] = Definitions.try_emplace(SymbolId, Definition{Content, Frame, Pc});
    if (IsNew)
        return;
    bool IsSamePlace = Found->second.Frame == Frame && Found->second.Pc == Pc;
    Found->second.Content = IsSamePlace ? Content : MakeValue(ValueKind::Unknown);
}

void ExportGraph::AddAlias(unsigned SymbolId, unsigned TargetId)
{
    Definitions[SymbolId].Content = MakeValue(ValueKind::Variable, TargetId);
}

void ExportGraph::AddClosure(unsigned SymbolId, unsigned Frame, unsigned Owner, unsigned Pc)
{
    Define(SymbolId, MakeValue(ValueKind::Function, Frame), Owner, Pc);
    Frames[Frame].Owner = Owner;
    Frames[Frame].CreationPc = Pc;
}

unsigned ExportGraph::AddFunction(const Prototype &Proto, unsigned PrototypeId, const ControlFlow &Flow,
                                  const RegisterHistory &Symbols, const std::vector<unsigned> &UpvalueSymbols,
                                  const std::vector<unsigned> &Parameters)
{
    unsigned FrameId = unsigned(Frames.size());
    Frames.push_back({PrototypeId, Parameters, {}});

    std::vector<unsigned> ReturnNodes;
    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
        if (Proto.Instructions[Node].Op == Opcode::Return)
            ReturnNodes.push_back(Node);
    auto RunsBeforeEveryReturn = [&](unsigned Node)
    {
        for (unsigned Return : ReturnNodes)
            if (!Flow.Dominates(Node, Return))
                return false;
        return true;
    };

    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
    {
        const auto &Instr = Proto.Instructions[Node];
        if (Symbols.RegisterCount() == 0)
            continue;

        auto Register = [&](unsigned Number)
        {
            Symbols.CheckPlace(Node, Number);
            return MakeValue(ValueKind::Variable, Symbols.Before(Node, Number));
        };
        auto StringKey = [&](unsigned Constant)
        {
            return "s" + Proto.Constants[Constant].Text;
        };
        auto AddWrite = [&](unsigned Table, Value Content, std::string Key, Value DynamicKey = {})
        {
            Writes.push_back({Register(Table), std::move(Content), std::move(Key), FrameId, RunsBeforeEveryReturn(Node),
                              std::move(DynamicKey)});
        };

        Value Output = MakeValue(ValueKind::Unknown);
        switch (Instr.Op)
        {
        case Opcode::NewTable:
        case Opcode::NewClass:
            Output = MakeValue(ValueKind::Table, ++TableCount);
            break;
        case Opcode::LoadNumber:
            Output = MakeValue(ValueKind::Literal, 0, "n" + std::to_string(Instr.D));
            break;
        case Opcode::DuplicateTable:
        case Opcode::LoadConstant:
        case Opcode::GetImport:
            Output = MakeConstant(Proto, unsigned(Instr.D));
            break;
        case Opcode::Construct:
            Output = MakeConstant(Proto, Proto.Feedback[Instr.Aux].Value);
            break;
        case Opcode::LoadConstantExtended:
            Output = MakeConstant(Proto, Instr.Aux);
            break;
        case Opcode::Move:
            Output = Register(Instr.B);
            break;
        case Opcode::GetUpvalue:
            if (Instr.B < UpvalueSymbols.size() && UpvalueSymbols[Instr.B] != NoSymbol)
                Output = MakeValue(ValueKind::Variable, UpvalueSymbols[Instr.B]);
            break;
        case Opcode::GetGlobal:
            Output = MakeValue(ValueKind::Global, 0, Proto.Constants[Instr.Aux].Text);
            break;

        case Opcode::GetTableString:
        case Opcode::NameCall:
            Output = MakeValue(ValueKind::Member, 0, StringKey(Instr.Aux), {Register(Instr.B)});
            break;
        case Opcode::GetUserdataString:
        case Opcode::NameCallUserdata:
            Output = MakeValue(ValueKind::Member, 0, StringKey(Instr.Aux & 65535), {Register(Instr.B)});
            break;
        case Opcode::GetTableNumber:
            Output = MakeValue(ValueKind::Member, 0, "n" + std::to_string(Instr.C + 1), {Register(Instr.B)});
            break;
        case Opcode::GetTable:
            Output = MakeValue(ValueKind::Member, 0, {}, {Register(Instr.B), Register(Instr.C)});
            break;

        case Opcode::SetTableString:
            AddWrite(Instr.B, Register(Instr.A), StringKey(Instr.Aux));
            break;
        case Opcode::NewClassMember:
            if (Instr.B == 0)
                AddWrite(Instr.A, Register(Instr.C), StringKey(Instr.Aux));
            break;
        case Opcode::SetUserdataString:
            AddWrite(Instr.B, Register(Instr.A), StringKey(Instr.Aux & 65535));
            break;
        case Opcode::SetTableNumber:
            AddWrite(Instr.B, Register(Instr.A), "n" + std::to_string(Instr.C + 1));
            break;
        case Opcode::SetTable:
            AddWrite(Instr.B, Register(Instr.A), AnyKey, Register(Instr.C));
            break;
        case Opcode::SetList:
            if (Instr.C)
                for (unsigned Item = 0; Item < Instr.C - 1; ++Item)
                    AddWrite(Instr.A, Register(Instr.B + Item), "n" + std::to_string(Instr.Aux + Item));
            else
            {
                AddWrite(Instr.A, MakeValue(ValueKind::Unknown), AnyKey);
                Writes.back().AlwaysRuns = false;
            }
            break;

        case Opcode::Call:
        case Opcode::CallFeedback:
        {
            std::vector<Value> Inputs{Register(Instr.A)};
            for (unsigned Argument = 1; Argument < Instr.B; ++Argument)
                Inputs.push_back(Register(Instr.A + Argument));
            Output = MakeValue(ValueKind::Call, FrameId, {}, std::move(Inputs));
            Calls.push_back(Output);
            break;
        }
        case Opcode::Return:
        {
            bool HasValue = Instr.B == 2 || Instr.B == 0;
            Frames[FrameId].Returns.push_back({Instr.Pc, HasValue ? Register(Instr.A) : MakeValue(ValueKind::Unknown)});
            break;
        }
        case Opcode::NewClosure:
        case Opcode::DuplicateClosure:
            continue;
        default:
            break;
        }

        for (unsigned Written : WrittenRegisters(Instr, Proto))
        {
            Value Content = MakeValue(ValueKind::Unknown);
            if (Written == Instr.A)
                Content = Output;
            else if (IsMethodLookup(Instr) && Written == Instr.A + 1)
                Content = Register(Instr.B);
            Define(Symbols.After(Node, Written), std::move(Content), FrameId, Instr.Pc);
        }
    }
    return FrameId;
}

// Finding out what a value is

bool ExportGraph::IsWorkExceeded() const
{
    return Work > MaxWork;
}

ExportGraph::Value ExportGraph::Resolve(const Value &Input, const Arguments &Bound, unsigned Depth)
{
    if (!Input || Depth > MaxDepth || ++Work > MaxWork)
        return MakeValue(ValueKind::Unknown);

    if (!Resolving.insert(Input.get()).second)
        return MakeValue(ValueKind::Unknown);

    struct ResolvingGuard
    {
        std::set<const ValueNode *> &Resolving;
        const ValueNode *Node;

        ~ResolvingGuard()
        {
            Resolving.erase(Node);
        }
    } Guard{Resolving, Input.get()};

    switch (Input->Kind)
    {
    case ValueKind::Variable:
        return ResolveVariable(Input->Id, Bound, Depth);
    case ValueKind::Call:
        return ResolveCall(*Input, Bound, Depth);
    case ValueKind::Member:
    {
        std::string Key = Input->Key;
        if (Key.empty())
        {
            Value Index = Resolve(Input->Inputs[1], Bound, Depth + 1);
            if (Index->Kind != ValueKind::Literal)
                return MakeValue(ValueKind::Unknown);
            Key = Index->Key;
        }
        return FindField(Resolve(Input->Inputs[0], Bound, Depth + 1), Key, Bound, Depth + 1);
    }
    default:
        return Input;
    }
}

ExportGraph::Value ExportGraph::ResolveVariable(unsigned SymbolId, const Arguments &Bound, unsigned Depth)
{
    if (auto Argument = Bound.find(SymbolId); Argument != Bound.end())
        return Resolve(Argument->second, {}, Depth + 1);

    bool CanRemember = Bound.empty();
    if (CanRemember)
        if (auto Known = ResolvedVariables.find(SymbolId); Known != ResolvedVariables.end())
            return Known->second;

    auto Found = Definitions.find(SymbolId);
    if (Found == Definitions.end())
        return MakeValue(ValueKind::Unknown);
    Value Result = Resolve(Found->second.Content, Bound, Depth + 1);
    if (CanRemember && Result->Kind != ValueKind::Unknown)
        ResolvedVariables[SymbolId] = Result;
    return Result;
}

ExportGraph::Value ExportGraph::ResolveCall(const ValueNode &Call, const Arguments &Bound, unsigned Depth)
{
    Value Callee = Resolve(Call.Inputs[0], Bound, Depth + 1);

    if (Callee->Kind == ValueKind::Global && Callee->Key == "setmetatable" && Call.Inputs.size() == 3)
    {
        Value Object = Resolve(Call.Inputs[1], Bound, Depth + 1);
        Value Metatable = Resolve(Call.Inputs[2], Bound, Depth + 1);
        if (Object->Kind != ValueKind::Table)
            return MakeValue(ValueKind::Unknown);
        return MakeValue(ValueKind::Table, Object->Id, {}, {Metatable});
    }
    if (Callee->Kind != ValueKind::Function)
        return MakeValue(ValueKind::Unknown);

    ActiveFrames.insert(Callee->Id);
    const auto &Called = Frames[Callee->Id];
    Arguments Inner = Bound;
    for (unsigned Index = 0; Index < Called.Parameters.size(); ++Index)
    {
        bool IsGiven = Index + 1 < Call.Inputs.size();
        Inner[Called.Parameters[Index]] =
            IsGiven ? Resolve(Call.Inputs[Index + 1], Bound, Depth + 1) : MakeValue(ValueKind::Unknown);
    }

    Value Result;
    for (const auto &Return : Called.Returns)
    {
        Value Candidate = Resolve(Return.Returned, Inner, Depth + 1);
        if (Result && !IsSameValue(Result, Candidate))
            return MakeValue(ValueKind::Unknown);
        Result = Candidate;
    }
    return Result ? Result : MakeValue(ValueKind::Unknown);
}

std::string ExportGraph::ResolveKey(const TableWrite &Write, const Arguments &Bound, unsigned Depth)
{
    if (!Write.DynamicKey)
        return Write.Key;
    Value Key = Resolve(Write.DynamicKey, Bound, Depth);
    return Key->Kind == ValueKind::Literal ? Key->Key : Write.Key;
}

ExportGraph::Value ExportGraph::FindField(const Value &Table, const std::string &Key, const Arguments &Bound,
                                          unsigned Depth)
{
    if (!Table || Table->Kind != ValueKind::Table || Depth > MaxDepth || ++Work > MaxWork)
        return MakeValue(ValueKind::Unknown);
    if (EscapedTables.contains(Table->Id))
        return MakeValue(ValueKind::Unknown);

    Value Result;
    for (const auto &Write : Writes)
    {
        std::string WrittenKey = ResolveKey(Write, Bound, Depth + 1);
        if ((WrittenKey != Key && WrittenKey != AnyKey) || !ActiveFrames.contains(Write.Frame))
            continue;
        if (!IsSameValue(Resolve(Write.Table, Bound, Depth + 1), Table))
            continue;
        if (!Write.AlwaysRuns || WrittenKey == AnyKey)
            return MakeValue(ValueKind::Unknown);
        Value Content = Resolve(Write.Content, Bound, Depth + 1);
        if (Result && !IsSameValue(Result, Content))
            return MakeValue(ValueKind::Unknown);
        Result = Content;
    }
    if (Result)
        return Result;

    if (!Table->Inputs.empty())
    {
        const Value &Metatable = Table->Inputs[0];
        Value Parent = FindField(Metatable, "s__index", Bound, Depth + 1);
        if (Parent->Kind == ValueKind::Table)
            return FindField(Parent, Key, Bound, Depth + 1);
    }
    return MakeValue(ValueKind::Unknown);
}

void ExportGraph::FindActiveFrames(unsigned MainFrame)
{
    ActiveFrames = {MainFrame};
    EscapedTables.clear();
    for (unsigned Pass = 0; Pass < Frames.size(); ++Pass)
    {
        std::size_t CountBefore = ActiveFrames.size();
        for (const auto &Call : Calls)
        {
            if (!ActiveFrames.contains(Call->Id))
                continue;
            Value Callee = Resolve(Call->Inputs[0]);
            if (Callee->Kind == ValueKind::Function)
                ActiveFrames.insert(Callee->Id);
            if (Callee->Kind == ValueKind::Global && Callee->Key == "setmetatable")
                continue;
            for (unsigned Index = 1; Index < Call->Inputs.size(); ++Index)
            {
                Value Argument = Resolve(Call->Inputs[Index]);
                if (Argument->Kind == ValueKind::Table)
                    EscapedTables.insert(Argument->Id);
            }
        }
        if (ActiveFrames.size() == CountBefore)
            break;
    }
    ResolvedVariables.clear();
}

std::set<std::string> ExportGraph::FindFieldKeys()
{
    std::set<std::string> Keys;
    for (const auto &Write : Writes)
    {
        std::string Key = ResolveKey(Write, {}, 0);
        if (Key != "s__index" && Key != AnyKey)
            Keys.insert(Key);
    }
    return Keys;
}

// Searching for exports

struct ExportGraph::ExportSearch
{
    ExportGraph &Graph;
    unsigned MainFrame;
    std::set<std::string> Keys;
    std::vector<ReturnSite> Returns;
    std::map<unsigned, std::string> Paths;

    void Visit(const Value &Found, const std::string &Path, const std::vector<std::string> &Steps,
               std::set<unsigned> VisitedTables)
    {
        if (Graph.IsWorkExceeded() || Steps.size() > MaxPathLength || !Found)
            return;
        if (Found->Kind == ValueKind::Function)
        {
            AddFunction(Found, Path, Steps);
            return;
        }
        if (Found->Kind != ValueKind::Table || !VisitedTables.insert(Found->Id).second)
            return;

        for (const auto &Key : Keys)
        {
            Value Field = Graph.FindField(Found, Key);
            if (Field->Kind != ValueKind::Function && Field->Kind != ValueKind::Table)
                continue;
            auto FieldSteps = Steps;
            FieldSteps.push_back(Key);
            Visit(Field, Path + FieldAccess(Key), FieldSteps, VisitedTables);
        }
    }

    void AddFunction(const Value &Function, const std::string &Path, const std::vector<std::string> &Steps)
    {
        unsigned Parent = Function->Id;
        unsigned CreationPc = 0;
        for (unsigned Level = 0; Level < MaxDepth && Parent < Graph.Frames.size(); ++Level)
        {
            CreationPc = Graph.Frames[Parent].CreationPc;
            Parent = Graph.Frames[Parent].Owner;
            if (Parent == MainFrame)
                break;
        }

        for (const auto &Return : Returns)
        {
            if (Parent == MainFrame && Return.Pc < CreationPc)
                continue;
            Value Other = Return.Returned;
            for (const auto &Step : Steps)
                Other = Graph.FindField(Other, Step);
            if (!IsSameValue(Other, Function))
                return;
        }

        unsigned PrototypeId = Graph.Frames[Function->Id].PrototypeId;
        auto [Known, IsNew] = Paths.try_emplace(PrototypeId, Path);
        if (!IsNew && Path.size() < Known->second.size())
            Known->second = Path;
    }
};

std::map<unsigned, std::string> ExportGraph::FindExports(unsigned MainFrame)
{
    Work = 0;
    Resolving.clear();
    ResolvedVariables.clear();
    if (MainFrame >= Frames.size())
        return {};

    FindActiveFrames(MainFrame);
    ExportSearch Search{*this, MainFrame, FindFieldKeys(), {}, {}};
    for (const auto &Return : Frames[MainFrame].Returns)
        Search.Returns.push_back({Return.Pc, Resolve(Return.Returned)});
    for (const auto &Return : Search.Returns)
        Search.Visit(Return.Returned, {}, {}, {});

    if (IsWorkExceeded())
        return {};
    return std::move(Search.Paths);
}
}
