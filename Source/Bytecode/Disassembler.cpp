#include "Bytecode.hpp"
#include "Literals.hpp"

#include <iomanip>
#include <sstream>

namespace Astra
{
namespace
{
void PrintConstant(std::ostream &Out, unsigned Index, const Constant &Value)
{
    Out << "  K" << Index << " [" << unsigned(Value.Kind) << "] ";
    if (Value.Kind == ConstantKind::String)
        Out << QuoteString(Value.Text);
    else if (Value.Kind == ConstantKind::Number)
        Out << FormatNumber(Value.Number);
    else
        Out << Value.Index;
    Out << '\n';
}

void PrintInstruction(std::ostream &Out, const Instruction &Instr)
{
    Out << std::setw(6) << Instr.Pc << "  " << std::left << std::setw(18) << OpcodeName(Instr.Op) << std::right
        << " A=" << Instr.A << " B=" << Instr.B << " C=" << Instr.C << " D=" << Instr.D;

    unsigned Words = Instr.NextPc - Instr.Pc - unsigned(Instr.Captures.size());
    if (Words == 2)
        Out << " AUX=" << Instr.Aux;
    if (Instr.JumpTarget() != -1)
        Out << " -> " << Instr.JumpTarget();
    Out << '\n';

    for (const auto &Captured : Instr.Captures)
        Out << "        CAPTURE " << unsigned(Captured.Kind) << " " << Captured.Index << '\n';
}

void PrintPrototype(std::ostream &Out, unsigned Id, const Prototype &Proto)
{
    Out << "\nFunction " << Id << " " << QuoteString(Proto.Name) << " (line " << Proto.Line << ")\n";
    for (const auto &Variable : Proto.Locals)
        Out << "  Local R" << Variable.Register << " " << QuoteString(Variable.Name) << " [" << Variable.StartPc << ","
            << Variable.EndPc << ")\n";
    for (unsigned Index = 0; Index < Proto.Constants.size(); ++Index)
        PrintConstant(Out, Index, Proto.Constants[Index]);
    for (const auto &Instr : Proto.Instructions)
        PrintInstruction(Out, Instr);
}
}

std::string Disassemble(std::string_view Bytecode, const Options &Settings)
{
    ValidateOptions(Settings);
    Chunk Parsed = ReadBytecode(Bytecode, Settings);

    std::ostringstream Out;
    Out << "; Bytecode v" << Parsed.Version << ", types v" << Parsed.TypeVersion << "\n";
    for (unsigned Id = 0; Id < Parsed.Prototypes.size(); ++Id)
        PrintPrototype(Out, Id, Parsed.Prototypes[Id]);

    std::string Text = Out.str();
    if (Text.size() > Settings.MaxOutputBytes)
        throw Error("Disassembly exceeds output limit");
    return Text;
}
}
