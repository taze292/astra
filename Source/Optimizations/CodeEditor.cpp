#include "CodeEditor.hpp"

#include <cmath>
#include <limits>

namespace Astra
{
namespace
{
constexpr unsigned None = NewInstruction::None;

class CodeEditor
{
public:
    explicit CodeEditor(Prototype &Proto)
        : Proto(Proto), Count(unsigned(Proto.Instructions.size())), NewNodes(Count + 1)
    {
    }

    void Apply(const std::vector<CodeChange> &Changes)
    {
        unsigned Node = 0;
        for (const auto &Change : Changes)
        {
            Keep(Node, Change.First);
            Insert(Change);
            Node = Change.End;
        }
        Keep(Node, Count);
        NewNodes[Count] = unsigned(Code.size());
        Finish();
    }

private:
    struct Entry
    {
        Instruction Instr;
        unsigned OldTarget = None;
        unsigned NewTarget = None;
        unsigned Line = 0;
    };

    Prototype &Proto;
    const unsigned Count;
    std::vector<unsigned> NewNodes;
    std::vector<Entry> Code;

    unsigned LineOf(unsigned Node) const
    {
        return Proto.Lines.empty() ? 0 : Proto.Lines[Proto.Instructions[Node].Pc];
    }

    void Keep(unsigned First, unsigned End)
    {
        for (unsigned Node = First; Node < End; ++Node)
        {
            NewNodes[Node] = unsigned(Code.size());
            const auto &Instr = Proto.Instructions[Node];
            Code.push_back({Instr, TargetNode(Proto, Instr), None, LineOf(Node)});
        }
    }

    void Insert(const CodeChange &Change)
    {
        const auto Start = unsigned(Code.size());
        for (unsigned Node = Change.First; Node < Change.End; ++Node)
            NewNodes[Node] = Start;
        for (const auto &Added : Change.Code)
        {
            if (Added.OldNode != None && Added.OldNode != Change.First)
                NewNodes[Added.OldNode] = unsigned(Code.size());
            const unsigned Inner = Added.InnerTarget == None ? None : Start + Added.InnerTarget;
            const unsigned Line = Added.OldNode == None ? 0 : LineOf(Added.OldNode);
            Code.push_back({Added.Instr, Added.OldTarget, Inner, Line});
        }
    }

    void Finish()
    {
        const auto OldInstructions = std::move(Proto.Instructions);
        const auto OldSize = unsigned(Proto.Code.size());
        const bool HasLines = !Proto.Lines.empty();

        unsigned Pc = 0;
        for (auto &Added : Code)
        {
            const unsigned Words = Added.Instr.NextPc - Added.Instr.Pc;
            Added.Instr.Pc = Pc;
            Pc += Words;
            Added.Instr.NextPc = Pc;
        }
        auto PcOf = [&](unsigned Node)
        {
            return Node < Code.size() ? Code[Node].Instr.Pc : Pc;
        };

        std::vector<unsigned> NewPcs(OldSize + 1, Pc);
        for (unsigned Node = 0; Node < Count; ++Node)
            for (unsigned Old = OldInstructions[Node].Pc; Old < OldInstructions[Node].NextPc; ++Old)
                NewPcs[Old] = PcOf(NewNodes[Node]);
        for (auto &Local : Proto.Locals)
        {
            Local.StartPc = Local.StartPc <= 1 ? Local.StartPc : NewPcs[Local.StartPc];
            Local.EndPc = NewPcs[Local.EndPc];
        }
        std::erase_if(Proto.Locals, [](const DebugLocal &Local) { return Local.StartPc >= Local.EndPc; });

        Proto.Instructions.clear();
        Proto.Lines.clear();
        Proto.Code.assign(Pc, 0);
        Proto.PcToInstruction.assign(Pc, -1);
        for (auto &Added : Code)
        {
            auto &Instr = Added.Instr;
            const unsigned Target = Added.NewTarget != None   ? Added.NewTarget
                                    : Added.OldTarget != None ? NewNodes[Added.OldTarget]
                                                              : None;
            if (Target != None)
                SetTarget(Instr, int(PcOf(Target)));
            if (HasLines)
                Proto.Lines.insert(Proto.Lines.end(), Instr.NextPc - Instr.Pc, Added.Line);
            Proto.PcToInstruction[Instr.Pc] = int(Proto.Instructions.size());
            Proto.Instructions.push_back(std::move(Instr));
        }
    }

    static void SetTarget(Instruction &Instr, int Pc)
    {
        const int Offset = Pc - int(Instr.Pc) - 1;
        if (HasJumpOffset(Instr.Op))
            Instr.D = Offset;
        else if (Instr.Op == Opcode::JumpExtended)
            Instr.E = Offset;
        else
            Instr.C = unsigned(Offset);
    }
};
}

// Making instructions

Instruction MakeInstruction(Opcode Op, unsigned A, unsigned B, unsigned C)
{
    Instruction Instr;
    Instr.Op = Op;
    Instr.NextPc = InstructionWords(Op);
    Instr.A = A;
    Instr.B = B;
    Instr.C = C;
    return Instr;
}

Instruction LoadValue(Prototype &Proto, unsigned Register, const Constant &Value)
{
    constexpr double Smallest = std::numeric_limits<std::int16_t>::min();
    constexpr double Largest = std::numeric_limits<std::int16_t>::max();

    if (Value.Kind == ConstantKind::Nil)
        return MakeInstruction(Opcode::LoadNil, Register);
    if (Value.Kind == ConstantKind::Boolean)
        return MakeInstruction(Opcode::LoadBoolean, Register, Value.Index ? 1 : 0);
    const double Number = Value.Number;
    const bool IsShort = Value.Kind == ConstantKind::Number && Number >= Smallest && Number <= Largest &&
                         Number == std::trunc(Number) && !(Number == 0 && std::signbit(Number));
    if (IsShort)
    {
        auto Instr = MakeInstruction(Opcode::LoadNumber, Register);
        Instr.D = int(Number);
        return Instr;
    }
    auto Instr = MakeInstruction(Opcode::LoadConstant, Register);
    Instr.D = int(AddConstant(Proto, Value));
    return Instr;
}

unsigned AddConstant(Prototype &Proto, const Constant &Value)
{
    Proto.Constants.push_back(Value);
    ++Proto.AddedConstants;
    return unsigned(Proto.Constants.size() - 1);
}

Constant MakeNumber(double Number)
{
    Constant Value;
    Value.Kind = ConstantKind::Number;
    Value.Number = Number;
    return Value;
}

Constant MakeText(std::string Text)
{
    Constant Value;
    Value.Kind = ConstantKind::String;
    Value.Text = std::move(Text);
    return Value;
}

// Changing the code of a function

unsigned TargetNode(const Prototype &Proto, const Instruction &Instr)
{
    if (IsFastCall(Instr.Op))
        return unsigned(Proto.InstructionAt(Instr.Pc + Instr.C + 1));
    const int Target = Instr.JumpTarget();
    return Target < 0 ? None : unsigned(Proto.InstructionAt(unsigned(Target)));
}

void ChangeCode(Prototype &Proto, const std::vector<CodeChange> &Changes)
{
    if (!Changes.empty())
        CodeEditor(Proto).Apply(Changes);
}
}
