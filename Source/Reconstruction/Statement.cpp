#include "Statement.hpp"

#include "Placeholders.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
bool Contains(const std::vector<unsigned> &Symbols, unsigned SymbolId)
{
    return std::find(Symbols.begin(), Symbols.end(), SymbolId) != Symbols.end();
}

bool MentionsPlaceholder(const Statement &Current, unsigned SymbolId, const std::string &Placeholder);

bool MentionsPlaceholder(const StatementList &List, unsigned SymbolId, const std::string &Placeholder)
{
    return std::any_of(List.begin(), List.end(),
                       [&](const Statement &Current) { return MentionsPlaceholder(Current, SymbolId, Placeholder); });
}

bool MentionsPlaceholder(const Statement &Current, unsigned SymbolId, const std::string &Placeholder)
{
    return Current.Text.find(Placeholder) != std::string::npos || Contains(Current.Targets, SymbolId) ||
           Contains(Current.OuterVariables, SymbolId) || MentionsPlaceholder(Current.Body, SymbolId, Placeholder) ||
           MentionsPlaceholder(Current.ElseBody, SymbolId, Placeholder);
}
}

Statement MakeStatement(StatementKind Kind, std::string Text)
{
    Statement Result;
    Result.Kind = Kind;
    Result.Text = std::move(Text);
    return Result;
}

Statement MakeAssignment(unsigned Target, std::string Value, bool IsPure, bool IsCall)
{
    Statement Result = MakeStatement(StatementKind::Assign, std::move(Value));
    Result.Targets = {Target};
    Result.IsPure = IsPure;
    Result.IsCall = IsCall;
    return Result;
}

bool EndsList(StatementKind Kind)
{
    return Kind == StatementKind::Return || Kind == StatementKind::Break || Kind == StatementKind::Continue;
}

bool IsLoop(StatementKind Kind)
{
    return Kind == StatementKind::While || Kind == StatementKind::For;
}

bool MentionsSymbol(const Statement &Current, unsigned SymbolId)
{
    return MentionsPlaceholder(Current, SymbolId, SymbolPlaceholder(SymbolId));
}

bool MentionsSymbol(const StatementList &List, unsigned SymbolId)
{
    return MentionsPlaceholder(List, SymbolId, SymbolPlaceholder(SymbolId));
}

bool IsSameStatement(const Statement &Left, const Statement &Right)
{
    return Left.Kind == Right.Kind && Left.Targets == Right.Targets && Left.Text == Right.Text &&
           Left.OuterVariables == Right.OuterVariables && IsSameList(Left.Body, Right.Body) &&
           IsSameList(Left.ElseBody, Right.ElseBody);
}

bool IsSameList(const StatementList &Left, const StatementList &Right)
{
    return Left.size() == Right.size() && std::equal(Left.begin(), Left.end(), Right.begin(), IsSameStatement);
}
}
