#pragma once

#include "AnalysisBudget.hpp"
#include "ControlFlow.hpp"
#include "Operation.hpp"

#include <map>
#include <optional>
#include <set>
#include <vector>

namespace Astra
{
struct UpvalueSource
{
    enum class Place
    {
        Nowhere,
        Register,
        Upvalue
    };

    Place Where = Place::Nowhere;
    unsigned Index = 0;
    bool CanChange = false;
};

struct Argument
{
    enum class Kind
    {
        Unused,
        Register,
        Constant
    };

    Kind Source = Kind::Unused;
    unsigned Register = 0;
    Constant Value;
};

struct InlinedCall
{
    unsigned First = 0;
    unsigned End = 0;
    std::vector<Argument> Arguments;
    unsigned FirstResult = 0;
    unsigned ResultCount = 0;
    RegisterSet UsedResults;
    unsigned OperationCount = 0;
};

struct Body
{
    const Prototype &Proto;
    const ControlFlow &Flow;
};

class FunctionMatcher
{
public:
    FunctionMatcher(Body Callee, Body Caller, RegisterSet SharedRegisters, std::vector<UpvalueSource> Upvalues,
                    ConstantNumbers &Constants, AnalysisBudget &Budget);

    std::optional<InlinedCall> MatchAt(unsigned First);

private:
    struct ReadyField
    {
        int Table = MatchValues::Unknown;
        TemplateField Field;

        bool operator==(const ReadyField &) const = default;
    };

    struct Position
    {
        Registers Callee;
        Registers Caller;
        unsigned CalleeNode = 0;
        unsigned CallerNode = 0;
        std::vector<ReadyField> ReadyFields;
    };

    struct Binding
    {
        int Value = MatchValues::Unknown;
        bool IsGuess = false;
        bool IsConfirmed = false;
        std::optional<bool> IsTrue;
    };

    struct Guess
    {
        std::optional<Constant> Value;
        bool IsTrue = false;
    };

    enum class ParameterUse
    {
        Condition,
        Number,
        Text,
        Anything
    };

    struct ReturnPoint
    {
        Position At;
        std::vector<int> Values;
        bool IsOpen = false;
    };

    using NodePair = std::pair<unsigned, unsigned>;

    const Body Callee;
    const Body Caller;
    const RegisterSet SharedRegisters;
    const std::vector<UpvalueSource> Upvalues;
    const bool IsSilent;
    AnalysisBudget &Budget;

    MatchValues Values;
    Position Start;
    std::map<unsigned, Guess> Guesses;
    unsigned Attempts = 0;
    unsigned Steps = 0;

    std::vector<Binding> Bindings;
    std::map<NodePair, Position> Visited;
    std::map<NodePair, std::set<int>> Joined;
    std::map<NodePair, ReturnPoint> Returns;
    std::vector<Position> Pending;
    std::vector<unsigned> CoveredNodes;
    std::map<unsigned, ParameterUse> UnknownParameters;
    std::vector<Constant> LikelyValues;

    Operation Wanted;
    Operation Found;
    Registers OldCaller;
    std::vector<Binding> OldBindings;
    std::vector<unsigned> Path;

    // Trying values for parameters

    static ParameterUse UseIn(Opcode Kind);
    std::optional<InlinedCall> TryWithGuesses(unsigned First, unsigned Depth, unsigned OldSteps);
    std::vector<Guess> PossibleValues(unsigned First, unsigned Parameter, ParameterUse Use) const;
    void NoteUnknownParameters(int Value, ParameterUse Use);

    // Running both functions

    bool Run(unsigned First);
    bool Advance(Position &Current);
    bool CanMatchNext(const Position &Current) const;
    bool RunQuietly(const Body &Code, Registers &State, unsigned &Node, std::vector<unsigned> *CallerPath);
    bool RunOnce(const Body &Code, Registers &State, unsigned &Node, std::vector<unsigned> *CallerPath);
    bool ReadBoth(const Position &Current);
    bool AddReturn(Position &Current);
    bool RunTogether(Position &Current, const Operation &Left, const Operation &Right);
    bool FollowBoth(Position &Current, const Operation &Left, const Operation &Right);
    bool RunKnown(Position &Current, const Operation &Left);
    bool RunKnownLoop(Position &Current, const Operation &Left);
    std::optional<bool> KnownBranch(const Operation &Branch) const;
    bool HasSameLine(unsigned CalleeNode, unsigned CallerNode) const;
    bool HasSameUpvalues(const Position &Current);
    void ForgetSharedValues(Position &Current);

    // Tables that are created with their values

    static bool HasSameFields(const Operation &Left, const Operation &Right);
    static bool HasSameReadyFields(const Position &Left, const Position &Right);
    bool UseReadyField(Position &Current, const Operation &Left, bool &IsUsed);
    bool HidesReadyTables(const Position &Current, const Operation &Left) const;
    bool Contains(int Value, int Table) const;

    // Comparing values

    int Resolve(int Value) const;
    const Constant *KnownConstant(int Value) const;
    std::optional<bool> KnownTruth(int Value) const;
    bool HasSimpleTruth(int Value) const;
    bool IsSame(int Left, int Right);
    bool AreSame(const std::vector<int> &Left, const std::vector<int> &Right);
    bool HasSameInputs(const Operation &Left, const Operation &Right);
    void Confirm(int Value, bool IsProof);

    // Joining paths

    enum class Arrival
    {
        New,
        Changed,
        Known
    };

    Arrival Arrive(const Position &Current);
    bool Join(Position &Known, const Position &Current);

    // Finding the end

    std::optional<InlinedCall> FindEnd(unsigned First);
    std::set<unsigned> PossibleEnds();
    std::optional<InlinedCall> EndAt(unsigned First, unsigned End);
    bool RunToEnd(Position &At, unsigned First, unsigned End, std::vector<unsigned> &Path);
    bool IsCalleeLine(unsigned CallerNode) const;
    bool IsFollowedByCallee(unsigned End) const;
    unsigned FinalTarget(unsigned Node) const;
    bool IsClosed(unsigned First, const std::vector<bool> &IsCovered) const;
    bool HasSameFinalUpvalues(const std::vector<ReturnPoint> &Points, unsigned First,
                              const std::vector<bool> &IsCovered);
    bool FindResults(InlinedCall &Call, const std::vector<ReturnPoint> &Points, const std::vector<unsigned> &Changed);
    bool FindArguments(InlinedCall &Call) const;
};
}
