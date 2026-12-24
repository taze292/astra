#include "StatementCleanup.hpp"

#include "BranchCleanup.hpp"
#include "ExpressionInliner.hpp"
#include "TableFolder.hpp"
#include "VariableUses.hpp"

namespace Astra
{
bool CleanUpStatements(FunctionState &Function, StatementList &Statements)
{
    bool HasChanged = CleanUpBranches(Function.Program, Statements);
    VariableUses Uses = CountUses(Statements);
    HasChanged |= InlineExpressions(Function, Uses, Statements);
    HasChanged |= FoldTables(Function, Uses, Statements);
    return HasChanged;
}
}
