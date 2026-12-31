#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Astra
{
enum class StatementKind : std::uint8_t
{
    Assign,
    Raw,
    Function,
    Class,
    Return,
    Break,
    Continue,
    If,
    While,
    For,
    Block
};

struct TableField
{
    std::string Key;
    std::string Value;
};

struct Statement
{
    StatementKind Kind = StatementKind::Raw;
    bool IsPure = false;
    bool IsCall = false;
    bool IsTableConstructor = false;
    bool IsListItem = false;
    bool HasAllValues = false;

    std::vector<unsigned> Targets;

    std::string Text;

    std::vector<Statement> Body;
    std::vector<Statement> ElseBody;

    std::vector<unsigned> OuterVariables;
    std::vector<TableField> Fields;
};

using StatementList = std::vector<Statement>;

Statement MakeStatement(StatementKind Kind, std::string Text = {});
Statement MakeAssignment(unsigned Target, std::string Value, bool IsPure = false, bool IsCall = false);

bool EndsList(StatementKind Kind);
bool IsLoop(StatementKind Kind);

bool MentionsSymbol(const Statement &Current, unsigned SymbolId);
bool MentionsSymbol(const StatementList &List, unsigned SymbolId);

bool IsSameStatement(const Statement &Left, const Statement &Right);
bool IsSameList(const StatementList &Left, const StatementList &Right);

template <typename List, typename Visitor> void ForEachStatement(List &Statements, const Visitor &Visit)
{
    for (auto &Current : Statements)
    {
        Visit(Current);
        ForEachStatement(Current.Body, Visit);
        ForEachStatement(Current.ElseBody, Visit);
    }
}

template <typename Node, typename Visitor> void ForEachInside(Node &Current, const Visitor &Visit)
{
    Visit(Current);
    ForEachStatement(Current.Body, Visit);
    ForEachStatement(Current.ElseBody, Visit);
}
}
