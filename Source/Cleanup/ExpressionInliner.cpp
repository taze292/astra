#include "ExpressionInliner.hpp"

#include "EvaluationOrder.hpp"
#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"
#include "StatementEditor.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
bool Contains(const std::string &Text, const std::string &Part)
{
    return Text.find(Part) != std::string::npos;
}

struct WriteCounts
{
    unsigned Direct = 0;
    unsigned All = 0;
};

class EarlierWrites
{
public:
    explicit EarlierWrites(StatementEditor &List) : List(List) {}

    WriteCounts CountBefore(std::size_t Index, unsigned SymbolId)
    {
        for (; End < Index; ++End)
            Count(List[End], 1);
        const auto *Found = Counts.Find(SymbolId);
        return Found ? *Found : WriteCounts();
    }

    void GoBackTo(std::size_t Index)
    {
        while (End > Index)
            Count(List[--End], ~0u);
    }

private:
    StatementEditor &List;
    SymbolMap<WriteCounts> Counts;
    std::size_t End = 0;

    void Count(const Statement &Current, unsigned Change)
    {
        for (unsigned SymbolId : Current.Targets)
            Counts[SymbolId].Direct += Change;
        ForEachInside(Current,
                      [&](const Statement &Inner)
                      {
                          for (unsigned SymbolId : Inner.Targets)
                              Counts[SymbolId].All += Change;
                      });
    }
};

class ExpressionInliner
{
public:
    ExpressionInliner(FunctionState &Function, VariableUses &Uses)
        : Function(Function), Program(Function.Program), Uses(Uses)
    {
    }

    bool HasChanged = false;

    // Going through the statements

    void CleanList(StatementList &List)
    {
        CleanInnerLists(List);
        StatementEditor Editor(List);
        EarlierWrites Writes(Editor);
        Earlier = &Writes;
        for (std::size_t Index = 0; Index < Editor.Size();)
        {
            Writes.GoBackTo(Index);
            Editor.MoveTo(Index + 1);
            Outcome Result = CleanStatement(Editor, Index);
            HasChanged |= Result != Outcome::Unchanged;
            if (Result == Outcome::Unchanged || Result == Outcome::Rewritten)
                ++Index;
            else if (Result == Outcome::Inlined && Index > 0)
                --Index;
        }
        List = Editor.Release();
    }

private:
    enum class Outcome
    {
        Unchanged,
        Rewritten,
        Removed,
        Inlined
    };

    FunctionState &Function;
    ProgramState &Program;
    VariableUses &Uses;

    SymbolMap<unsigned> OuterWrites;
    EarlierWrites *Earlier = nullptr;

    void CleanInnerLists(StatementList &List)
    {
        std::vector<unsigned> Written;
        for (auto &Current : List)
        {
            CleanList(Current.Body);
            CleanList(Current.ElseBody);
            ForEachInside(Current,
                          [&](const Statement &Inner)
                          {
                              for (unsigned SymbolId : Inner.Targets)
                                  ++OuterWrites[SymbolId];
                              Written.insert(Written.end(), Inner.Targets.begin(), Inner.Targets.end());
                          });
        }
        for (unsigned SymbolId : Written)
            --OuterWrites[SymbolId];
    }

    Outcome CleanStatement(StatementEditor &List, std::size_t Index)
    {
        const auto &Current = List[Index];
        if (Current.Kind == StatementKind::Class)
            return MoveIntoClass(List, Index) ? Outcome::Rewritten : Outcome::Unchanged;
        if (Current.Kind != StatementKind::Assign)
            return Outcome::Unchanged;
        if (Current.Targets.size() == 3 && MoveIntoLoopHeader(List, Index))
            return Outcome::Removed;
        if (Current.Targets.size() != 1)
            return Outcome::Unchanged;

        if (ReplaceCopy(List, Index))
            return Outcome::Removed;
        if (NameFunction(List, Index))
            return Outcome::Rewritten;
        if (MoveIntoReturn(List, Index))
            return Outcome::Inlined;
        if (MoveIntoCopy(List, Index) || InlineFunction(List, Index) || RemoveUnused(List, Index))
            return Outcome::Removed;
        if (InlineConstant(List, Index) || InlineValue(List, Index))
            return Outcome::Inlined;
        return Outcome::Unchanged;
    }

    // Copies, names, and returns

    bool IsTemporary(const Symbol &Variable) const
    {
        return !Variable.IsBoxed && !Variable.IsShared && !Variable.IsParameter && !Variable.IsCaptured &&
               !Variable.IsDebugName && !Variable.KeepSpelling;
    }

    bool HasOneValue(unsigned SymbolId) const
    {
        const auto Found = Uses.CountsOf(SymbolId);
        const bool IsGiven = Program.Symbols[SymbolId].IsParameter && !Found.IsLoopVariable;
        return Found.Writes + IsGiven <= 1;
    }

    bool ReplaceCopy(StatementEditor &List, std::size_t Index)
    {
        const unsigned Target = List[Index].Targets[0];
        const auto Source = AsSymbol(List[Index].Text);
        const auto &Copy = Program.Symbols[Target];
        bool CanRemove =
            !Copy.MustKeep || (Copy.IsCaptured && !Copy.IsDebugName && !Copy.KeepSpelling && !Copy.IsParameter);
        if (!Source || *Source == Target || !CanRemove || Uses.WriteCount(Target) != 1 || !Function.IsStable(Target) ||
            !Function.IsStable(*Source) || !IsFinalValue(Index, *Source, Copy))
            return false;

        const unsigned Expected = Uses.ReadCount(Target);
        const std::string TargetText = SymbolPlaceholder(Target);
        unsigned Found = 0;
        std::size_t End = Index + 1;
        for (; Found < Expected && End < List.Size(); ++End)
            ForEachInside(List[End], [&](const Statement &Inner)
                          { Found += CountOccurrences(Inner.Text, TargetText, Expected + 1); });
        if (Expected == 0 || Found != Expected)
            return false;

        const std::string SourceText = SymbolPlaceholder(*Source);
        for (std::size_t Later = Index + 1; Later < End; ++Later)
            ForEachInside(List[Later],
                          [&](Statement &Inner)
                          {
                              ReplaceAll(Inner.Text, TargetText, SourceText);
                              std::replace(Inner.OuterVariables.begin(), Inner.OuterVariables.end(), Target, *Source);
                          });
        Uses.Counts[*Source].Reads += Expected - 1;
        if (Copy.IsCaptured)
        {
            Program.Symbols[*Source].IsCaptured = true;
            Program.Symbols[*Source].MustKeep = true;
        }
        List.Remove(Index);
        return true;
    }

    bool IsFinalValue(std::size_t Index, unsigned Source, const Symbol &Copy)
    {
        const auto &Variable = Program.Symbols[Source];
        const unsigned WriteCount = Uses.WriteCount(Source);
        if (WriteCount == 0)
            return Variable.IsParameter || Variable.Owner != Function.Id;
        if (HasOneValue(Source))
        {
            if (Uses.CountsOf(Source).IsLoopVariable)
                return true;
            if (Earlier->CountBefore(Index, Source).Direct > 0)
                return true;
        }

        if (Variable.Owner != Function.Id || Copy.IsCaptured || Variable.IsCaptured)
            return false;
        const unsigned *Outer = OuterWrites.Find(Source);
        return (Outer ? *Outer : 0) + Earlier->CountBefore(Index, Source).All == WriteCount;
    }

    bool MoveIntoLoopHeader(StatementEditor &List, std::size_t Index)
    {
        if (Index + 1 >= List.Size() || List[Index + 1].Kind != StatementKind::For)
            return false;
        std::vector<std::string> Names;
        for (unsigned SymbolId : List[Index].Targets)
        {
            if (!Uses.IsUsedOnce(SymbolId))
                return false;
            Names.push_back(SymbolPlaceholder(SymbolId));
        }
        const std::string Suffix = " in " + Join(Names);
        std::string &Header = List[Index + 1].Text;
        if (!Header.ends_with(Suffix))
            return false;
        Header.replace(Header.size() - Suffix.size(), Suffix.size(), " in " + List[Index].Text);
        List.Remove(Index);
        return true;
    }

    bool NameFunction(StatementEditor &List, std::size_t Index)
    {
        auto &Current = List[Index];
        const unsigned Target = Current.Targets[0];
        if (!IsFunctionValue(Current.Text) || Uses.ReadCount(Target) != 1 || Index + 1 >= List.Size())
            return false;
        const auto &Store = List[Index + 1];
        const std::string Suffix = " = " + SymbolPlaceholder(Target);
        if (Store.Kind != StatementKind::Raw || !Store.Text.ends_with(Suffix))
            return false;

        std::string Name = Store.Text.substr(0, Store.Text.size() - Suffix.size());
        const bool IsMember = Contains(Name, ".");
        const bool IsGlobal =
            Function.Settings.PreserveRegisters && IsIdentifier(Name) && Program.GlobalNames.contains(Name);
        if ((!IsMember && !IsGlobal) || Contains(Name, "[") || !IsPrefixExpression(Name) ||
            (IsMember && Function.IsPrivateHere(Name.substr(Name.rfind('.') + 1))))
            return false;

        if (IsMember)
            UseMethodSyntax(Current, Name);
        Current.Text = "function " + Name + Current.Text.substr(std::string_view("function").size());
        Current.Kind = StatementKind::Function;
        Current.Targets.clear();
        List.Remove(Index + 1);
        return true;
    }

    void UseMethodSyntax(Statement &Current, std::string &Name)
    {
        const std::size_t Start = std::string_view("function(").size();
        auto Parameters = FindSymbols(Current.Text.substr(Start, Current.Text.find(')') - Start));
        if (!Function.Settings.MethodSyntax || Parameters.empty() || !Program.UseSelf(Parameters.front(), Current.Text))
            return;

        Name[Name.rfind('.')] = ':';
        std::size_t Length = SymbolPlaceholder(Parameters.front()).size();
        if (Current.Text.compare(Start + Length, 2, ", ") == 0)
            Length += 2;
        Current.Text.erase(Start, Length);
    }

    bool MoveIntoClass(StatementEditor &List, std::size_t Index)
    {
        auto &Class = List[Index];
        if (Class.Targets.size() != 1 || Uses.ReadCount(Class.Targets[0]) != 1 || Index + 1 >= List.Size())
            return false;
        const std::string ClassText = SymbolPlaceholder(Class.Targets[0]);
        const std::string ClassName = Program.Symbols[Class.Targets[0]].OriginalName;
        const auto &Store = List[Index + 1];

        std::optional<unsigned> Target;
        if (Store.Kind == StatementKind::Assign && Store.Targets.size() == 1 && Store.Text == ClassText)
            Target = Store.Targets[0];
        else if (Store.Kind == StatementKind::Raw && Store.Text.ends_with(" = " + ClassText))
        {
            const std::string Name = Store.Text.substr(0, Store.Text.size() - ClassText.size() - 3);
            Target = AsSymbol(Name);
            if (Name != ClassName && !Target)
                return false;
        }
        else
            return false;

        if (Target)
        {
            auto &Variable = Program.Symbols[*Target];
            if (Variable.IsBoxed || (!HasNoName(Variable) && Variable.OriginalName != ClassName))
                return false;
            Program.SetName(*Target, ClassName, true);
            Variable.MustKeep = true;
            Variable.IsClass = true;
        }
        const bool IsOwnVariable = Store.Kind == StatementKind::Assign;
        if (!IsOwnVariable)
            Class.Text = NameClass(Class.Text, Target ? SymbolPlaceholder(*Target) : ClassName);
        Class.Targets = Store.Targets;
        List.Remove(Index + 1);
        return true;
    }

    bool MoveIntoReturn(StatementEditor &List, std::size_t Index)
    {
        const auto &Current = List[Index];
        const unsigned Target = Current.Targets[0];
        if (Index + 1 >= List.Size() || List[Index + 1].Kind != StatementKind::Return ||
            List[Index + 1].Text != SymbolPlaceholder(Target))
            return false;
        if (!IsTemporary(Program.Symbols[Target]) || NestingDepth(Current.Text) >= MaxInlineNesting)
            return false;
        List[Index + 1].Text = Current.IsCall ? LimitToOneValue(Current.Text) : Current.Text;
        auto &Counts = Uses.Counts[Target];
        --Counts.Writes;
        --Counts.Reads;
        List.Remove(Index);
        return true;
    }

    bool MoveIntoCopy(StatementEditor &List, std::size_t Index)
    {
        auto &Current = List[Index];
        const unsigned Source = Current.Targets[0];
        const auto &Variable = Program.Symbols[Source];
        if (!Uses.IsUsedOnce(Source) || !Function.IsStable(Source) || Variable.IsParameter || Index + 1 >= List.Size())
            return false;
        auto &Copy = List[Index + 1];
        if (Copy.Kind != StatementKind::Assign || Copy.Targets.size() != 1 || Copy.Targets[0] == Source ||
            Copy.Text != SymbolPlaceholder(Source))
            return false;

        auto &Target = Program.Symbols[Copy.Targets[0]];
        if (HasNoName(Target) && !HasNoName(Variable))
        {
            Program.CopyName(Copy.Targets[0], Source);
            Target.MustKeep |= Variable.MustKeep;
        }
        Copy.Text = std::move(Current.Text);
        Copy.IsPure = Current.IsPure;
        Copy.IsCall = Current.IsCall;
        List.Remove(Index);
        return true;
    }

    // Putting values where they are used

    bool InlineFunction(StatementEditor &List, std::size_t Index)
    {
        const auto &Current = List[Index];
        const unsigned Target = Current.Targets[0];
        if (!Uses.IsUsedOnce(Target) || !IsTemporary(Program.Symbols[Target]) || !IsFunctionValue(Current.Text))
            return false;

        const std::string Name = SymbolPlaceholder(Target);
        std::size_t Next = Index + 1;
        while (Next < List.Size() && !IsReadInside(List[Next], Name))
            ++Next;
        if (Next == List.Size())
            return false;
        auto &User = List[Next];
        const std::size_t Start = User.Text.find(Name);
        bool IsSimple =
            User.Kind == StatementKind::Assign || User.Kind == StatementKind::Raw || User.Kind == StatementKind::Return;
        if (!IsSimple || Start == std::string::npos || IsIndexedOrCalled(User.Text, Start + Name.size()))
            return false;
        ReplaceAll(User.Text, Name, Current.Text);
        User.IsPure = false;
        List.Remove(Index);
        return true;
    }

    static bool IsReadInside(const Statement &Current, const std::string &Name)
    {
        bool IsRead = false;
        ForEachInside(Current, [&](const Statement &Inner) { IsRead |= Contains(Inner.Text, Name); });
        return IsRead;
    }

    bool CanInline(unsigned Target) const
    {
        return !Program.Symbols[Target].MustKeep && Uses.WriteCount(Target) == 1;
    }

    bool RemoveUnused(StatementEditor &List, std::size_t Index)
    {
        const unsigned Target = List[Index].Targets[0];
        if (!CanInline(Target) || Uses.ReadCount(Target) != 0 || !List[Index].IsPure)
            return false;
        List.Remove(Index);
        return true;
    }

    bool InlineConstant(StatementEditor &List, std::size_t Index)
    {
        const auto &Current = List[Index];
        const unsigned Target = Current.Targets[0];
        if (!CanInline(Target) || Uses.ReadCount(Target) != 1 || !Current.IsPure || Contains(Current.Text, "\n"))
            return false;
        for (unsigned SymbolId : FindSymbols(Current.Text))
            if (!Function.IsStable(SymbolId) || !HasOneValue(SymbolId))
                return false;

        const std::string Name = SymbolPlaceholder(Target);
        for (std::size_t Next = Index + 1; Next < List.Size(); ++Next)
        {
            auto &User = List[Next];
            if (!User.Body.empty() || !User.ElseBody.empty() || User.Kind == StatementKind::While)
                return false;
            if (CountOccurrences(User.Text, Name, 2) != 1)
                continue;
            if (User.Kind == StatementKind::Class && !CanBeExtended(Current.Text))
                return false;
            if (NestingDepth(Current.Text) + NestingDepth(User.Text) >= MaxInlineNesting)
                return false;
            std::size_t End = User.Text.find(Name) + Name.size();
            ReplaceAll(User.Text, Name, ParenthesizeFor(Current.Text, User.Text, End));
            List.Remove(Index);
            return true;
        }
        return false;
    }

    bool InlineValue(StatementEditor &List, std::size_t Index)
    {
        const auto &Current = List[Index];
        const unsigned Target = Current.Targets[0];
        if (!CanInline(Target) || Uses.ReadCount(Target) != 1)
            return false;
        std::size_t Next = Index + 1;
        while (Next < List.Size() && CanMovePast(Current, List[Next]))
            ++Next;
        if (Next == List.Size())
            return false;

        auto &User = List[Next];
        const std::string Name = SymbolPlaceholder(Target);
        const std::size_t Start = User.Text.find(Name);
        if (Start == std::string::npos || User.Kind == StatementKind::While || User.Kind == StatementKind::Function ||
            CountOccurrences(User.Text, Name, 2) != 1 ||
            (User.Kind == StatementKind::Class && !CanBeExtended(Current.Text)))
            return false;
        const std::size_t End = Start + Name.size();
        const std::string Before = User.Text.substr(0, Start);
        if (Contains(Current.Text, "\n") && !Current.IsTableConstructor && !IsWholeValue(User, Before, End))
            return false;
        if (!CanRunAfter(Current, User, Before) || (Current.IsTableConstructor && IsIndexedOrCalled(User.Text, End)) ||
            NestingDepth(Current.Text) + NestingDepth(User.Text) >= MaxInlineNesting)
            return false;

        std::string Value = Current.Text;
        if (Current.IsCall && IsMultiValuePosition(User.Text, Start, End, EndsWithList(User, Before)))
            Value = LimitToOneValue(Value);
        ReplaceAll(User.Text, Name, ParenthesizeFor(Value, User.Text, End));
        User.IsPure = User.IsPure && Current.IsPure;
        User.IsCall = User.IsCall || Current.IsCall;
        List.Remove(Index);
        return true;
    }

    static bool IsWholeValue(const Statement &User, const std::string &Before, std::size_t End)
    {
        const bool StoresValue = User.Kind == StatementKind::Raw && Before.ends_with(" = ");
        return StoresValue && End == User.Text.size() && !Contains(Before, "\n") && !User.IsListItem;
    }

    // Keeping the order in which code runs

    static bool EndsWithList(const Statement &User, const std::string &Before)
    {
        if (User.Kind == StatementKind::Return)
            return true;
        if (User.Kind == StatementKind::Assign)
            return User.Targets.size() > 1;
        return User.Kind == StatementKind::Raw && SplitAtOperator(Before, " = ").size() > 1 &&
               SplitAtOperator(Before.substr(0, Before.find(" = ")), ",").size() > 1;
    }

    bool CanMovePast(const Statement &Value, const Statement &Other) const
    {
        if (Other.Kind == StatementKind::Raw && Other.IsListItem && !Other.HasAllValues)
            return IsUnrelatedItem(Value, Other);
        if (Other.Kind != StatementKind::Assign || !Other.IsPure || !Other.Body.empty() ||
            Other.Text.find(SymbolStart) != std::string::npos)
            return false;
        return std::all_of(Other.Targets.begin(), Other.Targets.end(),
                           [&](unsigned SymbolId)
                           {
                               return Function.IsStable(SymbolId) && Uses.WriteCount(SymbolId) == 1 &&
                                      !Contains(Value.Text, SymbolPlaceholder(SymbolId));
                           });
    }

    bool IsUnrelatedItem(const Statement &Value, const Statement &Store) const
    {
        const std::size_t Open = Store.Text.find('[');
        const std::size_t Close = Open == std::string::npos ? Open : FindClosingBracket(Store.Text, Open);
        if (Close == std::string::npos || Store.Text.compare(Close, 4, "] = ") != 0 ||
            Contains(Value.Text, Store.Text.substr(0, Open)))
            return false;
        const std::string Item = Store.Text.substr(Close + 4);
        const auto Source = AsSymbol(Item);
        return IsLiteral(Item) || (Source && Function.IsStable(*Source) && *Source != Value.Targets[0]);
    }

    bool CanRunAfter(const Statement &Value, const Statement &User, const std::string &Before) const
    {
        if (User.Kind == StatementKind::Class)
            return true;
        const auto Symbols = FindSymbols(Value.Text);
        if (Value.IsPure &&
            std::all_of(Symbols.begin(), Symbols.end(), [&](unsigned SymbolId) { return Function.IsStable(SymbolId); }))
            return true;

        const auto SymbolsBefore = FindSymbols(Before);
        if (SymbolsBefore.size() == 1)
        {
            const std::string First = SymbolPlaceholder(SymbolsBefore[0]);
            if (User.Kind == StatementKind::Raw && !Program.Symbols[SymbolsBefore[0]].IsBoxed &&
                Before == First + " = ")
                return true;
            if (Function.IsStable(SymbolsBefore[0]) && HasOneValue(SymbolsBefore[0]) && Before.starts_with(First) &&
                RunsLast(Before.substr(First.size())))
                return true;
        }

        for (unsigned SymbolId : SymbolsBefore)
        {
            const auto &Variable = Program.Symbols[SymbolId];
            bool CanChange = !Value.IsPure && (Variable.IsShared || Uses.WriteCount(SymbolId) > 1);
            if (Variable.IsBoxed || CanChange)
                return false;
        }
        return !RunsCodeBefore(Before, Function.ImportPaths);
    }

    static bool RunsLast(const std::string &Operation)
    {
        const auto Inside = [&](std::size_t Suffix)
        {
            return Operation.substr(1, Operation.size() - 1 - Suffix);
        };
        if (Operation.starts_with('.') && Operation.ends_with(" = "))
            return IsIdentifier(Inside(3));
        if (Operation.starts_with('[') && Operation.ends_with("] = "))
            return FindClosingBracket(Operation, 0) == Operation.size() - 4 && IsLiteral(Inside(4));
        if (Operation.starts_with(':') && Operation.ends_with('('))
            return IsIdentifier(Inside(1));
        return false;
    }
};
}

bool InlineExpressions(FunctionState &Function, VariableUses &Uses, StatementList &Statements)
{
    ExpressionInliner Inliner(Function, Uses);
    Inliner.CleanList(Statements);
    return Inliner.HasChanged;
}
}
