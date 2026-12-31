#pragma once

#include "ControlFlow.hpp"
#include "ProgramState.hpp"
#include "RegisterHistory.hpp"
#include "Statement.hpp"

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Astra
{
class StructureError : public Error
{
public:
    using Error::Error;
};

struct Upvalue
{
    std::string Value;
    std::string Box;
    std::string Name;
    bool IsReference = false;
    unsigned Class = None;
};

struct UnfinishedClass
{
    unsigned Register = None;
    unsigned SymbolId = None;
    unsigned Id = None;
};

struct FinishedClosure
{
    StatementList Copies;
    std::string Text;
};

class FunctionState
{
public:
    ProgramState &Program;
    const Options &Settings;
    const Prototype &Proto;
    const unsigned Id;
    const unsigned Depth;
    const ControlFlow Flow;
    const std::vector<Upvalue> Upvalues;

    std::vector<unsigned> Registers;
    std::vector<unsigned> Parameters;

    std::vector<unsigned> LocalSymbols;

    RegisterHistory Symbols;

    std::set<unsigned> SharedRegisters;
    std::set<unsigned> BoxedRegisters;
    std::set<unsigned> SharedSymbols;

    std::map<unsigned, std::vector<unsigned>> OuterVariables;

    std::unordered_map<unsigned, unsigned> DebugStarts;

    std::set<std::string> ImportPaths;

    unsigned ResultsSymbol = None;
    unsigned ResultBaseSymbol = None;
    unsigned ArgumentsSymbol = None;
    bool NeedsResults = false;
    bool NeedsResultBase = false;
    bool NeedsArguments = false;

    unsigned LocalsTable = None;
    std::set<unsigned> TableLocals;

    bool UsesStateMachine = false;
    bool UsesSafeCaptures = false;

    std::vector<unsigned> LoopVariables;
    std::unordered_map<unsigned, FinishedClosure> FinishedClosures;
    bool CanReuseClosures = false;

    bool IsInliningUndone = false;

    unsigned ExportFrame = None;

    unsigned InnermostClass = None;
    UnfinishedClass NewClass;

    FunctionState(ProgramState &Program, unsigned PrototypeId, std::vector<Upvalue> Upvalues, unsigned Depth);

    unsigned NodeAt(unsigned Pc) const;
    unsigned PcOf(unsigned Node) const;

    unsigned ReadSymbol(unsigned Register, unsigned Pc) const;
    unsigned WrittenSymbol(unsigned Register, unsigned Pc) const;

    std::string ReadText(unsigned Register, unsigned Pc) const;
    std::string SymbolText(unsigned SymbolId) const;

    Statement AssignRegister(unsigned Register, unsigned Pc, std::string Value, bool IsPure = false,
                             bool IsCall = false) const;

    bool IsStable(unsigned SymbolId) const;
    bool IsSharedOrBoxed(unsigned Register) const;

    bool IsMultiValueSymbol(unsigned SymbolId) const;

    std::vector<unsigned> OuterVariablesOf(unsigned LoopPc) const;
    bool IsPrivateHere(const std::string &Name) const;
    std::string MemberText(const std::string &Object, unsigned NameIndex) const;
    std::string ImportText(std::uint32_t Path) const;

    void StartAgain();
    void UseSafeCaptures();
    void UseStateMachine();

private:
    void AddSymbols();
    void LimitBoxes();
    void AddToExports();
    unsigned SymbolAt(unsigned (RegisterHistory::*Find)(unsigned, unsigned) const, unsigned Register,
                      unsigned Pc) const;
};
}
