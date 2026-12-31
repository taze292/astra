#pragma once

#include "CodeCopies.hpp"
#include "ConditionBuilder.hpp"
#include "FunctionState.hpp"
#include "InstructionTranslator.hpp"
#include "LoopAnalysis.hpp"
#include "ValueBuilder.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Astra
{
class RegionBuilder
{
public:
    explicit RegionBuilder(FunctionState &Function);

    StatementList Build();

private:
    struct ExitTarget
    {
        int Pc = -1;
        int Destination = -1;
    };

    struct LoopExits
    {
        ExitTarget Break;
        ExitTarget Continue;

        ExitTarget NormalBreak;
        unsigned CompletedSymbol = None;
    };

    struct Region
    {
        unsigned StartPc;
        unsigned EndPc;
        unsigned Node;
        unsigned Limit;
        LoopExits Exits;
        unsigned Level;
        unsigned LoopStart;
        StatementList Statements;
        bool IsFinished = false;
    };

    struct LoopEnd
    {
        unsigned FinishNode;
        unsigned FinishPc;
        unsigned Node;
        unsigned BreakPc;
        bool HasFinishCode = false;
        unsigned CompletedSymbol = None;
    };

    FunctionState &Function;
    ProgramState &Program;
    const Prototype &Proto;
    const std::vector<Instruction> &Instructions;
    const ControlFlow &Flow;
    InstructionTranslator Translator;
    ValueBuilder Values;
    ConditionBuilder Conditions;
    LoopRanges Loops;
    std::vector<unsigned> VisitCounts;
    CodeCopies Copies;
    unsigned CopiedNodes = 0;

    StatementList BuildRegion(unsigned StartPc, unsigned EndPc, const LoopExits &Exits, unsigned Level,
                              unsigned LoopStart = None);
    void SkipUnreachable(Region &Current) const;
    StatementList BuildInner(const Region &Outer, unsigned StartPc, unsigned EndPc);
    void BuildNext(Region &Current);
    void CountVisit(const Region &Current);
    std::string RegionText(const Region &Current) const;

    ExitTarget MakeExit(int Pc) const;
    bool IsLoopExit(const LoopExits &Exits, int Target) const;
    bool AddExit(const Region &Current, int Target, StatementList &Out);
    void BuildJump(Region &Current);
    int SkipJumpIsland(const Instruction &Instr, int Target) const;

    void BuildWhileLoop(Region &Current);
    void BuildNumericLoop(Region &Current);
    void BuildGenericLoop(Region &Current);
    LoopExits ForLoopExits(const LoopEnd &End, const Instruction &Tail) const;
    bool IsNextRound(const Region &Current) const;
    LoopEnd FindLoopEnd(Region &Current, const LoopNodes &Loop);
    bool IsSeparateReturn(const LoopNodes &Loop, const LoopEnd &End) const;
    bool LeadsTo(unsigned FirstNode, unsigned EndNode, unsigned Target) const;
    void AddCompletedSymbol(Region &Current, LoopEnd &End);
    void FinishLoop(Region &Current, Statement Loop, const LoopEnd &End, const char *LoopName);

    void BuildBranch(Region &Current);
    bool NeedsFlag(const Region &Current, const BranchTest &Test, const std::vector<SeparatedTest> &Others) const;
    std::optional<unsigned> FindTestedVariable(const BranchTest &First, const std::vector<SeparatedTest> &Others) const;
    BranchTest BuildWithVariable(Region &Current, const BranchTest &First, const std::vector<SeparatedTest> &Others,
                                 unsigned Variable);
    BranchTest BuildFlag(Region &Current, const BranchTest &First, const std::vector<SeparatedTest> &Others);
    unsigned FindJoin(const Region &Current, const BranchTest &Test) const;
    unsigned ExtendPastLoops(const Region &Current, unsigned FirstNode, unsigned JoinPc) const;
};
}
