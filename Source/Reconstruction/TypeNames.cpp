#include "TypeNames.hpp"

#include "RegisterUse.hpp"
#include "SymbolMap.hpp"

#include <queue>

namespace Astra
{
namespace
{
// Names of types

enum TypeBits : unsigned
{
    NoType = 0,
    UnknownType = 1 << 0,
    TableType = 1 << 1,
    FunctionType = 1 << 2,
    StringType = 1 << 3,
    NumberType = 1 << 4,
    BooleanType = 1 << 5,
    VectorType = 1 << 6,
    IntegerType = 1 << 7
};

const char *TypeName(unsigned Types)
{
    switch (Types)
    {
    case TableType:
        return "Table";
    case FunctionType:
        return "Function";
    case StringType:
        return "String";
    case NumberType:
        return "Number";
    case BooleanType:
        return "Boolean";
    case VectorType:
        return "Vector";
    case IntegerType:
        return "Integer";
    default:
        return "";
    }
}

unsigned ConstantType(const Constant &Value)
{
    switch (Value.Kind)
    {
    case ConstantKind::Table:
    case ConstantKind::TableWithConstants:
        return TableType;
    case ConstantKind::Closure:
        return FunctionType;
    case ConstantKind::String:
        return StringType;
    case ConstantKind::Number:
        return NumberType;
    case ConstantKind::Boolean:
        return BooleanType;
    case ConstantKind::Vector:
    case ConstantKind::DoubleVector:
        return VectorType;
    case ConstantKind::Integer:
        return IntegerType;
    default:
        return UnknownType;
    }
}

unsigned ResultType(const Instruction &Instr, const Prototype &Proto)
{
    switch (Instr.Op)
    {
    case Opcode::NewTable:
    case Opcode::Construct:
        return TableType;
    case Opcode::NewClosure:
    case Opcode::DuplicateClosure:
        return FunctionType;
    case Opcode::LoadConstant:
    case Opcode::DuplicateTable:
        return ConstantType(Proto.Constants[unsigned(Instr.D)]);
    case Opcode::LoadConstantExtended:
        return ConstantType(Proto.Constants[Instr.Aux]);
    case Opcode::LoadNumber:
        return NumberType;
    case Opcode::LoadBoolean:
    case Opcode::Not:
        return BooleanType;
    default:
        return UnknownType;
    }
}
}

// Finding the types of parameters

void FindTypeNames(FunctionState &Function)
{
    const auto &Proto = Function.Proto;
    SymbolMap<unsigned> Types;
    SymbolMap<std::vector<unsigned>> Copies;
    std::queue<unsigned> Pending;
    auto AddTypes = [&](unsigned SymbolId, unsigned Added)
    {
        unsigned &Known = Types[SymbolId];
        if ((Known | Added) == Known)
            return;
        Known |= Added;
        Pending.push(SymbolId);
    };

    for (unsigned Register = 0; Register < Function.Symbols.RegisterCount(); ++Register)
        AddTypes(Function.Symbols.Before(0, Register), UnknownType);
    for (unsigned Node = 0; Node < Proto.Instructions.size(); ++Node)
    {
        if (!Function.Flow.IsReachable(Node))
            continue;
        const auto &Instr = Proto.Instructions[Node];
        for (unsigned Register : WrittenRegisters(Instr, Proto))
        {
            unsigned Target = Function.Symbols.After(Node, Register);
            if (Instr.Op == Opcode::Move)
                Copies[Function.Symbols.Before(Node, Instr.B)].push_back(Target);
            else
                AddTypes(Target, Register == Instr.A ? ResultType(Instr, Proto) : unsigned(UnknownType));
        }
    }

    while (!Pending.empty())
    {
        unsigned SymbolId = Pending.front();
        Pending.pop();
        if (const auto *Targets = Copies.Find(SymbolId))
            for (unsigned Copy : *Targets)
                AddTypes(Copy, Types[SymbolId]);
    }

    for (const auto &[SymbolId, Known] : Types.Entries)
        if (const std::string_view Name = TypeName(Known); !Name.empty())
            Function.Program.Symbols[SymbolId].TypeName = Name;
    for (unsigned SymbolId : Function.SharedSymbols)
        if (Function.Program.Symbols[SymbolId].IsBoxed)
            Function.Program.Symbols[SymbolId].TypeName = "Table";
}
}
