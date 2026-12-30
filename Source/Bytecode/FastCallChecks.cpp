#include "CodeChecks.hpp"
#include "RegisterUse.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
// The numbers of the functions that FASTCALL can run, in Luau's order

constexpr auto FunctionNames = std::to_array<std::string_view>({
    "",
    "assert",
    "math.abs",
    "math.acos",
    "math.asin",
    "math.atan2",
    "math.atan",
    "math.ceil",
    "math.cosh",
    "math.cos",
    "math.deg",
    "math.exp",
    "math.floor",
    "math.fmod",
    "math.frexp",
    "math.ldexp",
    "math.log10",
    "math.log",
    "math.max",
    "math.min",
    "math.modf",
    "math.pow",
    "math.rad",
    "math.sinh",
    "math.sin",
    "math.sqrt",
    "math.tanh",
    "math.tan",
    "bit32.arshift",
    "bit32.band",
    "bit32.bnot",
    "bit32.bor",
    "bit32.bxor",
    "bit32.btest",
    "bit32.extract",
    "bit32.lrotate",
    "bit32.lshift",
    "bit32.replace",
    "bit32.rrotate",
    "bit32.rshift",
    "type",
    "string.byte",
    "string.char",
    "string.len",
    "typeof",
    "string.sub",
    "math.clamp",
    "math.sign",
    "math.round",
    "rawset",
    "rawget",
    "rawequal",
    "table.insert",
    "table.unpack",
    "",
    "bit32.countlz",
    "bit32.countrz",
    "select",
    "rawlen",
    "bit32.extract",
    "getmetatable",
    "setmetatable",
    "tonumber",
    "tostring",
    "bit32.byteswap",
    "buffer.readi8",
    "buffer.readu8",
    "buffer.writeu8",
    "buffer.readi16",
    "buffer.readu16",
    "buffer.writeu16",
    "buffer.readi32",
    "buffer.readu32",
    "buffer.writeu32",
    "buffer.readf32",
    "buffer.writef32",
    "buffer.readf64",
    "buffer.writef64",
    "vector.magnitude",
    "vector.normalize",
    "vector.cross",
    "vector.dot",
    "vector.floor",
    "vector.ceil",
    "vector.abs",
    "vector.sign",
    "vector.clamp",
    "vector.min",
    "vector.max",
    "math.lerp",
    "vector.lerp",
    "math.isnan",
    "math.isinf",
    "math.isfinite",
});

std::string_view UsualName(std::string_view Name)
{
    if (Name == "unpack")
        return "table.unpack";
    if (Name == "buffer.writei8")
        return "buffer.writeu8";
    if (Name == "buffer.writei16")
        return "buffer.writeu16";
    if (Name == "buffer.writei32")
        return "buffer.writeu32";
    return Name;
}

class FastCallChecker
{
public:
    FastCallChecker(const Prototype &Proto, const Instruction &FastCall)
        : Proto(Proto), FastCall(FastCall), First(unsigned(Proto.InstructionAt(FastCall.NextPc))),
          Last(unsigned(Proto.InstructionAt(FastCall.Pc + FastCall.C + 1))), Call(Proto.Instructions[Last])
    {
    }

    void Check() const
    {
        for (unsigned Node = First; Node < Last; ++Node)
        {
            const Instruction &Between = Proto.Instructions[Node];
            if (Between.JumpTarget() >= 0 || IsCall(Between.Op) || IsFastCall(Between.Op) ||
                Between.Op == Opcode::Return)
                Fail("there is another instruction before its call");
        }
        CheckName();
        CheckArguments();
    }

private:
    const Prototype &Proto;
    const Instruction &FastCall;
    unsigned First;
    unsigned Last;
    const Instruction &Call;

    [[noreturn]] void Fail(const char *Message) const
    {
        throw Error(OpcodeName(FastCall.Op) + " at PC " + std::to_string(FastCall.Pc) + ": " + Message);
    }

    const Instruction *FindWriter(unsigned Register) const
    {
        for (unsigned Node = Last; Node > First; --Node)
        {
            const Instruction &Instr = Proto.Instructions[Node - 1];
            const RegisterRange Written = WrittenRegisters(Instr, Proto);
            if (Register >= *Written.begin() && Register < *Written.end())
                return &Instr;
        }
        return nullptr;
    }

    // The function

    std::string ImportName(const Constant &Import) const
    {
        std::string Name;
        const unsigned Count = Import.Index >> 30;
        for (unsigned Part = 0; Part < Count; ++Part)
            Name += (Part ? "." : "") + Proto.Constants[(Import.Index >> (20 - 10 * Part)) & 1023].Text;
        return Name;
    }

    void CheckName() const
    {
        if (FastCall.Op == Opcode::FastProtectedCall || FastCall.A >= FunctionNames.size() ||
            FunctionNames[FastCall.A].empty())
            return;

        const Instruction *Writer = FindWriter(Call.A);
        if (!Writer || (Writer->Op != Opcode::GetImport && Writer->Op != Opcode::GetGlobal))
            return;
        const std::string Name = Writer->Op == Opcode::GetImport ? ImportName(Proto.Constants[unsigned(Writer->D)])
                                                                 : Proto.Constants[Writer->Aux].Text;
        if (UsualName(Name) != FunctionNames[FastCall.A])
            Fail("it does not belong to the called function");
    }

    // The arguments

    void CheckArguments() const
    {
        switch (FastCall.Op)
        {
        case Opcode::FastCall1:
            CheckCount(1);
            CheckCopy(0, FastCall.B);
            break;
        case Opcode::FastCall2:
            CheckCount(2);
            CheckCopy(0, FastCall.B);
            CheckCopy(1, FastCall.Aux);
            break;
        case Opcode::FastCall2Constant:
            CheckCount(FastCall.A == unsigned(Builtin::BitExtractConstant) ? 3 : 2);
            CheckCopy(0, FastCall.B);
            if (FastCall.A != unsigned(Builtin::BitExtractConstant))
                CheckConstant(Proto.Constants[FastCall.Aux]);
            break;
        case Opcode::FastCall3:
            CheckCount(3);
            CheckCopy(0, FastCall.B);
            CheckCopy(1, FastCall.Aux & 255);
            CheckCopy(2, (FastCall.Aux >> 8) & 255);
            break;
        case Opcode::FastProtectedCall:
            if (Call.B && FastCall.B + 1 != Call.B)
                Fail("wrong number of arguments");
            break;
        default:
            break;
        }
    }

    void CheckCount(unsigned Count) const
    {
        const bool SelectsVarargs = FastCall.Op == Opcode::FastCall1 && FastCall.A == unsigned(Builtin::SelectVararg);
        if (Call.B != (SelectsVarargs ? 0 : Count + 1))
            Fail("wrong number of arguments");
    }

    void CheckCopy(unsigned Argument, unsigned Source) const
    {
        const unsigned Register = Call.A + 1 + Argument;
        const Instruction *Writer = FindWriter(Register);
        const bool IsSame = Writer ? Writer->Op == Opcode::Move && Writer->B == Source : Register == Source;
        if (!IsSame)
            Fail("its call uses other arguments");
    }

    void CheckConstant(const Constant &Value) const
    {
        const Instruction *Writer = FindWriter(Call.A + 2);
        bool IsSame = false;
        if (Writer)
            switch (Writer->Op)
            {
            case Opcode::LoadNil:
                IsSame = Value.Kind == ConstantKind::Nil;
                break;
            case Opcode::LoadBoolean:
                IsSame = Value.Kind == ConstantKind::Boolean && Value.Index == Writer->B;
                break;
            case Opcode::LoadNumber:
                IsSame = Value.Kind == ConstantKind::Number && Value.Number == Writer->D;
                break;
            case Opcode::LoadConstant:
                IsSame = unsigned(Writer->D) == FastCall.Aux;
                break;
            case Opcode::LoadConstantExtended:
                IsSame = Writer->Aux == FastCall.Aux;
                break;
            default:
                break;
            }
        if (!IsSame)
            Fail("its call uses other arguments");
    }
};
}

void CheckFastCall(const Prototype &Proto, const Instruction &FastCall)
{
    FastCallChecker(Proto, FastCall).Check();
}
}
