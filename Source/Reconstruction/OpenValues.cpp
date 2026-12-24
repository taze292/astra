#include "OpenValues.hpp"

#include "Placeholders.hpp"
#include "RegisterUse.hpp"
#include "SourceText.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr unsigned MaxSearchSteps = 64;

bool ProducesOpenValues(const Instruction &Instr)
{
    if (Instr.Op == Opcode::GetVarargs)
        return Instr.B == 0;
    return IsCall(Instr.Op) && Instr.C == 0;
}
}

Statement MakeListItem(const std::string &Table, unsigned Index, const std::string &Value)
{
    Statement Item = MakeStatement(StatementKind::Raw, Table + "[" + std::to_string(Index) + "] = " + Value);
    Item.IsListItem = true;
    return Item;
}

OpenValues::OpenValues(FunctionState &Function) : Function(Function), Proto(Function.Proto) {}

// Keeping values for later

bool OpenValues::TryKeep(const Instruction &Producer, const std::string &Text)
{
    if (!CanKeep(Producer))
        return false;
    Expression = Text;
    ExpressionRegister = Producer.A;
    return true;
}

bool OpenValues::AreStable(unsigned First, unsigned End, unsigned Pc) const
{
    for (unsigned Register = First; Register < End; ++Register)
        if (!Function.IsStable(Function.ReadSymbol(Register, Pc)))
            return false;
    return true;
}

bool OpenValues::CanKeep(const Instruction &Producer) const
{
    const auto &Instructions = Proto.Instructions;
    const auto &Predecessors = Function.Flow.Predecessors;
    auto CanOnlyFollow = [&](unsigned Node)
    {
        return Node < Instructions.size() && Predecessors[Node].size() == 1;
    };

    unsigned Node = Function.NodeAt(Producer.NextPc);
    if (Function.UsesStateMachine || Node >= Instructions.size())
        return false;

    bool HasMethod = IsMethodLookup(Instructions[Node].Op);
    if (HasMethod)
    {
        const auto &Method = Instructions[Node];
        if (Method.A + 2 > Producer.A || Method.B >= Producer.A || !CanOnlyFollow(Node))
            return false;
        if (!AreStable(Method.B, Method.B + 1, Method.Pc))
            return false;
        Node = Function.NodeAt(Method.NextPc);
    }

    unsigned LoadedRegister = None;
    while (!HasMethod && CanOnlyFollow(Node))
    {
        const auto &Between = Instructions[Node];
        bool IsFixedLoad = Between.Op == Opcode::GetImport ||
                           (Between.Op == Opcode::Move && AreStable(Between.B, Between.B + 1, Between.Pc)) ||
                           (Between.Op == Opcode::GetUpvalue && Between.B < Function.Upvalues.size() &&
                            !Function.Upvalues[Between.B].IsReference);
        if (LoadedRegister != None)
            break;
        if (IsFixedLoad && Between.A < Producer.A)
            LoadedRegister = Between.A;
        else if (Between.Op == Opcode::CloseUpvalues)
        {
            const auto &Boxed = Function.BoxedRegisters;
            if (std::any_of(Boxed.begin(), Boxed.end(), [&](unsigned Register) { return Register >= Between.A; }))
                return false;
        }
        else if (!IsFastCall(Between.Op) || Between.Op == Opcode::FinishConstruct)
            break;
        Node = Function.NodeAt(Between.NextPc);
    }
    if (!CanOnlyFollow(Node))
        return false;

    const auto &Consumer = Instructions[Node];
    if (LoadedRegister != None && Consumer.A != LoadedRegister)
        return false;
    if (IsCall(Consumer.Op) && Consumer.B == 0 && Consumer.A < Producer.A)
        return AreStable(Consumer.A + (HasMethod ? 2 : 0), Producer.A, Consumer.Pc);
    if (Consumer.Op == Opcode::Return && Consumer.B == 0 && Consumer.A <= Producer.A)
        return AreStable(Consumer.A + (HasMethod ? 2 : 0), Producer.A, Consumer.Pc);
    if (Consumer.Op == Opcode::SetList && Consumer.C == 0 && Consumer.B <= Producer.A && LoadedRegister == None)
        return AreStable(Consumer.B, Producer.A, Consumer.Pc);
    return false;
}

std::string OpenValues::ItemText(unsigned Table, const std::string &Index) const
{
    return SymbolPlaceholder(Table) + "[" + Index + "]";
}

// Writing them to variables

void OpenValues::Store(const Instruction &Producer, const std::string &Packed, StatementList &Out)
{
    Function.NeedsResults = true;
    Out.push_back(MakeStatement(StatementKind::Raw, SymbolPlaceholder(Function.ResultsSymbol) + " = " + Packed));
    Out.push_back(MakeStatement(StatementKind::Raw,
                                SymbolPlaceholder(Function.ResultBaseSymbol) + " = " + std::to_string(Producer.A)));
    for (unsigned Register = Producer.A; Register < Proto.StackSize; ++Register)
    {
        std::string Item = ItemText(Function.ResultsSymbol, std::to_string(Register - Producer.A + 1));
        Out.push_back(Function.AssignRegister(Register, Producer.Pc, Item, true));
    }
}

int OpenValues::FindStoredRegister(unsigned Pc) const
{
    unsigned Node = Function.NodeAt(Pc);
    int HighestWritten = -1;
    for (unsigned Step = 0; Step < MaxSearchSteps; ++Step)
    {
        Function.Program.Budget.Spend();
        const auto &Before = Function.Flow.Predecessors[Node];
        if (Before.size() != 1 || Before[0] >= Node)
            return -1;
        Node = Before[0];

        const auto &Instr = Proto.Instructions[Node];
        if (IsCall(Instr.Op) || Instr.Op == Opcode::GetVarargs)
        {
            bool IsSource = ProducesOpenValues(Instr) && HighestWritten < int(Instr.A);
            return IsSource ? int(Instr.A) : -1;
        }
        bool UsesValues = Instr.Op == Opcode::SetList && Instr.C == 0;
        if (UsesValues || IsGenericForPrepare(Instr.Op) || Instr.Op == Opcode::GenericForLoop)
            return -1;
        for (unsigned Register : WrittenRegisters(Instr, Proto))
            HighestWritten = std::max(HighestWritten, int(Register));
    }
    return -1;
}

// Using them

std::vector<std::string> OpenValues::Take(const Instruction &Consumer, unsigned First, const char *TableName,
                                          StatementList &Out)
{
    std::vector<std::string> Values;
    auto AddRegisters = [&](unsigned End)
    {
        for (unsigned Register = First; Register < End; ++Register)
            Values.push_back(Function.ReadText(Register, Consumer.Pc));
    };

    if (HasExpression())
    {
        AddRegisters(ExpressionRegister);
        Values.push_back(std::move(Expression));
        Expression.clear();
        return Values;
    }

    Function.NeedsResults = true;
    std::string Results = SymbolPlaceholder(Function.ResultsSymbol);
    if (int Stored = FindStoredRegister(Consumer.Pc); Stored >= int(First))
    {
        AddRegisters(unsigned(Stored));
        Values.push_back("table.unpack(" + Results + ", 1, " + Results + ".n)");
        return Values;
    }

    Function.NeedsResultBase = true;
    unsigned Table = Function.Program.AddSymbol(TableName, Function.Id, {.MustKeep = true});
    unsigned Index = Function.Program.AddSymbol("TupleIndex", Function.Id, {.MustKeep = true, .IsParameter = true});
    std::string ResultBase = SymbolPlaceholder(Function.ResultBaseSymbol);
    std::string IndexText = SymbolPlaceholder(Index);
    std::string Offset = ResultBase + " - " + std::to_string(First) + " + ";
    auto Emit = [&](std::string Text)
    {
        Out.push_back(MakeStatement(StatementKind::Raw, std::move(Text)));
    };

    Emit("local " + SymbolPlaceholder(Table) + " = {}");
    for (unsigned Register = First; Register < Proto.StackSize; ++Register)
        Emit("if " + ResultBase + " > " + std::to_string(Register) + " then " +
             ItemText(Table, std::to_string(Register - First + 1)) + " = " + Function.ReadText(Register, Consumer.Pc) +
             " end");
    Emit("for " + IndexText + " = 1, " + Results + ".n do\n" + Indentation(Function.Settings) +
         ItemText(Table, Offset + IndexText) + " = " + ItemText(Function.ResultsSymbol, IndexText) + "\nend");
    return {"table.unpack(" + SymbolPlaceholder(Table) + ", 1, " + Offset + Results + ".n)"};
}

void OpenValues::TakeForList(const Instruction &Consumer, StatementList &Out)
{
    std::string List = Function.ReadText(Consumer.A, Consumer.Pc);
    const unsigned First = Consumer.B;
    const unsigned FirstIndex = Consumer.Aux;
    auto Read = [&](unsigned Register)
    {
        return Function.ReadText(Register, Consumer.Pc);
    };
    auto Emit = [&](std::string Text)
    {
        Out.push_back(MakeStatement(StatementKind::Raw, std::move(Text)));
    };

    if (HasExpression() && ExpressionRegister >= First)
    {
        for (unsigned Register = First; Register < ExpressionRegister; ++Register)
            Out.push_back(MakeListItem(List, FirstIndex + Register - First, Read(Register)));
        Out.push_back(MakeListItem(List, FirstIndex + ExpressionRegister - First, Expression));
        Out.back().HasAllValues = true;
        Expression.clear();
        return;
    }

    Function.NeedsResults = true;
    int Stored = FindStoredRegister(Consumer.Pc);
    std::string Index = SymbolPlaceholder(
        Function.Program.AddSymbol("TupleIndex", Function.Id, {.MustKeep = true, .IsParameter = true}));
    std::string ItemIndex;
    if (Stored >= int(First))
    {
        for (unsigned Register = First; Register < unsigned(Stored); ++Register)
            Emit(List + "[" + std::to_string(FirstIndex + Register - First) + "] = " + Read(Register));
        ItemIndex = std::to_string(FirstIndex + unsigned(Stored) - First - 1) + " + " + Index;
    }
    else
    {
        Function.NeedsResultBase = true;
        std::string ResultBase = SymbolPlaceholder(Function.ResultBaseSymbol);
        for (unsigned Register = First; Register < Proto.StackSize; ++Register)
            Emit("if " + ResultBase + " > " + std::to_string(Register) + " then " + List + "[" +
                 std::to_string(FirstIndex + Register - First) + "] = " + Read(Register) + " end");
        ItemIndex =
            std::to_string(FirstIndex) + " + " + ResultBase + " - " + std::to_string(First) + " + " + Index + " - 1";
    }
    Emit("for " + Index + " = 1, " + SymbolPlaceholder(Function.ResultsSymbol) + ".n do\n" +
         Indentation(Function.Settings) + List + "[" + ItemIndex + "] = " + ItemText(Function.ResultsSymbol, Index) +
         "\nend");
}
}
