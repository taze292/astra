#pragma once

#include "KnownNames.hpp"

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Astra
{
class ProgramState;

enum class NameSource
{
    None,
    Counter,
    Items,
    StoredItems,
    ReturnedValue,
    Returned,
    Relation,
    UsedAsParameter,
    PassedArgument,
    AssignedValue,
    Setter,
    TypeOfValue,
    Members,
    ItemOfList,
    Field,
    Definition,
    NameProperty,
    Callback
};

class NameEvidence
{
public:
    void Suggest(unsigned SymbolId, const std::string &Name, NameSource Source);

    void CountWrite(unsigned SymbolId);
    unsigned WriteCount(unsigned SymbolId) const;
    void AddCopy(unsigned Copy, unsigned Original);
    void AddAssignment(unsigned Target, unsigned Value);
    void AddItem(unsigned List, unsigned Item, bool IsStored = false);
    void AddKey(unsigned Table, unsigned Key);
    void AddInlineMember(unsigned SymbolId);
    void AddMember(unsigned SymbolId, const std::string &Member);
    void AddOwnMember(const std::string &Member);

    void AddParameters(unsigned PrototypeId, const std::vector<unsigned> &Parameters);
    void AddFunction(unsigned SymbolId, unsigned PrototypeId);
    void AddMethod(const std::string &Name, unsigned Object, unsigned PrototypeId);
    void AddTable(unsigned SymbolId);
    void AddFunctionName(unsigned PrototypeId, const std::string &Name);
    void AddTimeStart(unsigned SymbolId);
    void AddReturn(unsigned PrototypeId, std::vector<unsigned> SymbolIds);
    void AddCall(unsigned Function, std::vector<unsigned> Arguments, std::vector<unsigned> Results = {});
    void AddMethodCall(const std::string &Name, unsigned Object, std::vector<unsigned> Arguments,
                       std::vector<unsigned> Results = {});
    void AddCallback(unsigned Function, NameList Parameters);
    void AddCallback(unsigned Function, const std::string &Parameter);

    void ApplyTo(ProgramState &Program);

private:
    struct Fact
    {
        unsigned SymbolId;
        std::string Name;
        NameSource Source;
    };

    struct Link
    {
        unsigned From;
        unsigned To;
    };

    struct FunctionCall
    {
        unsigned Function;
        std::string Method;
        unsigned Object;
        std::vector<unsigned> Arguments;
        std::vector<unsigned> Results;
    };

    struct Method
    {
        unsigned Object;
        unsigned PrototypeId;
    };

    struct Callback
    {
        unsigned Function;
        std::vector<std::string> Parameters;
    };

    std::vector<Fact> Facts;
    std::vector<Link> Copies;
    std::vector<Link> Assignments;
    std::vector<Link> Items;
    std::vector<Link> StoredItems;
    std::vector<Link> Keys;
    std::unordered_set<unsigned> InlineMembers;
    std::vector<FunctionCall> Calls;
    std::vector<Callback> Callbacks;
    std::vector<unsigned> WriteCounts;
    std::unordered_map<unsigned, std::set<std::string>> Members;
    std::set<std::string, std::less<>> OwnMembers;
    std::map<unsigned, std::vector<unsigned>> Parameters;
    std::map<unsigned, unsigned> Functions;
    std::unordered_map<std::string, std::vector<Method>> Methods;
    std::map<unsigned, std::vector<std::vector<unsigned>>> Returns;
    std::set<unsigned> Tables;
    std::set<unsigned> TimeStarts;
    std::map<unsigned, std::string> FunctionNames;

    friend class NameResolver;
};
}
