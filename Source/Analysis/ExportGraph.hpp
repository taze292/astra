#pragma once

#include "Bytecode.hpp"
#include "ControlFlow.hpp"
#include "RegisterTable.hpp"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Astra
{
class ExportGraph
{
public:
    unsigned AddFunction(const Prototype &Proto, unsigned PrototypeId, const ControlFlow &Flow,
                         const RegisterTable &ReadSymbols, const RegisterTable &WriteSymbols,
                         const std::vector<unsigned> &UpvalueSymbols, const std::vector<unsigned> &Parameters);

    void AddClosure(unsigned SymbolId, unsigned Frame, unsigned Owner, unsigned Pc);

    void AddAlias(unsigned SymbolId, unsigned TargetId);

    std::map<unsigned, std::string> FindExports(unsigned MainFrame);

private:
    enum class ValueKind
    {
        Unknown,
        Variable,
        Table,
        Function,
        Global,
        Literal,
        Member,
        Call
    };

    struct ValueNode;
    using Value = std::shared_ptr<const ValueNode>;

    struct ValueNode
    {
        ValueKind Kind = ValueKind::Unknown;
        unsigned Id = 0;
        std::string Key;
        std::vector<Value> Inputs;
    };

    struct ReturnSite
    {
        unsigned Pc;
        Value Returned;
    };

    struct Frame
    {
        unsigned PrototypeId;
        std::vector<unsigned> Parameters;
        std::vector<ReturnSite> Returns;
        unsigned Owner = ~0u;
        unsigned CreationPc = 0;
    };

    struct TableWrite
    {
        Value Table;
        Value Content;
        std::string Key;
        unsigned Frame;
        bool AlwaysRuns = true;
        Value DynamicKey;
    };

    struct Definition
    {
        Value Content;
        unsigned Frame = 0;
        unsigned Pc = 0;
    };

    struct ExportSearch;
    using Arguments = std::map<unsigned, Value>;

    std::vector<Frame> Frames;
    std::map<unsigned, Definition> Definitions;
    std::vector<TableWrite> Writes;
    std::vector<Value> Calls;
    unsigned TableCount = 0;

    unsigned Work = 0;
    std::set<unsigned> ActiveFrames;
    std::set<unsigned> EscapedTables;
    std::set<const ValueNode *> Resolving;
    std::map<unsigned, Value> ResolvedVariables;

    static Value MakeValue(ValueKind Kind, unsigned Id = 0, std::string Key = {}, std::vector<Value> Inputs = {});
    static bool IsSameValue(const Value &Left, const Value &Right);
    Value MakeConstant(const Prototype &Proto, unsigned Index);
    void Define(unsigned SymbolId, Value Content, unsigned Frame, unsigned Pc);

    bool IsWorkExceeded() const;
    Value Resolve(const Value &Input, const Arguments &Bound = {}, unsigned Depth = 0);
    Value ResolveVariable(unsigned SymbolId, const Arguments &Bound, unsigned Depth);
    Value ResolveCall(const ValueNode &Call, const Arguments &Bound, unsigned Depth);
    Value FindField(const Value &Table, const std::string &Key, const Arguments &Bound = {}, unsigned Depth = 0);
    std::string ResolveKey(const TableWrite &Write, const Arguments &Bound, unsigned Depth);
    void FindActiveFrames(unsigned MainFrame);
    std::set<std::string> FindFieldKeys();
};
}
