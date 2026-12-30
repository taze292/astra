#pragma once

#include "FunctionState.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace Astra
{
class ClosureTranslator
{
public:
    explicit ClosureTranslator(FunctionState &Function);

    std::string Translate(const Instruction &Instr, StatementList &Out);

    static unsigned CreatedPrototype(const Instruction &Instr, const Prototype &Proto);

private:
    struct NewClosure
    {
        const Instruction &Instr;
        unsigned PrototypeId;
        unsigned SelfSymbol = None;
    };

    struct LoopRange
    {
        unsigned Head;
        unsigned Tail;
        RegisterSet KeptRegisters;
    };

    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;
    std::unordered_map<unsigned, unsigned> WriteCounts;
    std::unordered_map<unsigned, unsigned> LastWriters;
    std::vector<LoopRange> Loops;

    void CountWrites();
    void FindLoops();
    RegisterSet FindKeptRegisters(unsigned Head, unsigned Tail) const;

    Upvalue TranslateCapture(NewClosure &Closure, const Capture &Taken, StatementList &Out);
    Upvalue CaptureItself(NewClosure &Closure, Upvalue Captured);
    Upvalue CaptureCopy(const std::string &Source, Upvalue Captured, StatementList &Out);
    bool IsNewEachRound(unsigned SymbolId, unsigned Register) const;
    bool NeverChangesAfter(unsigned Node, unsigned SymbolId, unsigned Register) const;
    bool IsMethodDefinition(const NewClosure &Closure) const;
    static bool UsesFirstParameter(const Prototype &Child);
};
}
