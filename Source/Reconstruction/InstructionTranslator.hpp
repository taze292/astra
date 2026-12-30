#pragma once

#include "ClassTranslator.hpp"
#include "ClosureTranslator.hpp"
#include "FunctionState.hpp"
#include "NameHints.hpp"
#include "OpenValues.hpp"

#include <string>

namespace Astra
{
struct JumpTest
{
    std::string Text;
    bool IsBoolean;
    bool JumpsWhenTrue;
};

class InstructionTranslator
{
public:
    explicit InstructionTranslator(FunctionState &Function);

    void Translate(const Instruction &Instr, StatementList &Out);

    JumpTest ReadTest(const Instruction &Instr) const;

    std::string ConditionText(const Instruction &Instr) const;

    bool HasUnfinishedClass() const;
    bool HasUnfinishedCall() const;
    void ForgetUnfinishedCall();

private:
    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;
    NameHints Names;
    OpenValues Open;
    ClosureTranslator Closures;
    ClassTranslator Classes;

    std::string MethodName;
    std::string MethodObject;
    unsigned MethodRegister = 0;
    bool IsPrivateMethod = false;

    std::string Read(unsigned Register, const Instruction &Instr) const;
    void StartMethodCall(const Instruction &Instr, const std::string &Name);
    void SetHint(const Instruction &Instr, std::string Hint);
    void Emit(std::string Text, StatementList &Out) const;
    void AssignRange(const Instruction &Instr, unsigned Count, const std::string &Text, bool IsMultiValue,
                     StatementList &Out) const;

    void TranslateConstant(const Instruction &Instr, unsigned Index, StatementList &Out);
    void TranslateClosure(const Instruction &Instr, StatementList &Out);
    std::string CalleeOfMethod(std::vector<std::string> &Arguments, StatementList &Out);
    void TranslateCall(const Instruction &Instr, StatementList &Out);
    void TranslateReturn(const Instruction &Instr, StatementList &Out);
    void TranslateOperator(const Instruction &Instr, StatementList &Out);
    void TranslateConcat(const Instruction &Instr, StatementList &Out);
    void TranslateTable(const Instruction &Instr, StatementList &Out);
    void TranslateList(const Instruction &Instr, StatementList &Out);
    void TranslateVarargs(const Instruction &Instr, StatementList &Out);
    bool HasSingleResult(const Instruction &Call) const;
};
}
