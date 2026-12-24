#include "TableFolder.hpp"

#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Placeholders.hpp"
#include "SourceText.hpp"
#include "StatementEditor.hpp"

#include <algorithm>
#include <charconv>
#include <deque>
#include <optional>

namespace Astra
{
namespace
{
constexpr std::size_t MaxMoveDistance = 64;

// Collecting the fields

class FieldCollector
{
public:
    enum class Result
    {
        Stop,
        Skip,
        Take
    };

    FieldCollector(const FunctionState &Function, const VariableUses &Uses, const Statement &Constructor)
        : Function(Function), Uses(Uses), Fields(Constructor.Fields), CompleteSize(Fields.size()),
          Table(SymbolPlaceholder(Constructor.Targets[0]))
    {
        for (std::size_t Index = 0; Index < Fields.size(); ++Index)
        {
            if (Fields[Index].Key.empty())
                ++NextArrayIndex;
            else
                FieldOfKey.emplace(Fields[Index].Key, Index);
        }
    }

    Result Add(const Statement &Next)
    {
        if (Next.Kind == StatementKind::Assign && Next.Targets.size() == 1)
        {
            bool IsOtherTable = Next.IsTableConstructor && Next.Text == "{}" && Waiting.empty();
            if (!IsOtherTable)
                return AddWaitingItem(Next);
            OtherTables.insert(Next.Targets[0]);
            return Result::Skip;
        }
        if (Next.Kind != StatementKind::Raw)
            return Result::Stop;
        auto Store = ReadStore(Next.Text);
        if (!Store || MentionsAny(Store->Value, OtherTables) || Store->Value.find(Table) != std::string::npos)
            return Result::Stop;
        bool IsAdded = Next.IsListItem ? AddArrayItem(*Store, Next) : AddNamedField(*Store);
        if (!IsAdded)
            return Result::Stop;
        if (IsComplete())
        {
            CompleteSize = Fields.size();
            FilledSinceComplete.clear();
        }
        return Result::Take;
    }

    bool IsComplete() const
    {
        return Waiting.empty();
    }

    std::vector<TableField> TakeCompleteFields()
    {
        Fields.resize(CompleteSize);
        for (std::size_t Index : FilledSinceComplete)
            Fields[Index].Value.clear();
        return std::move(Fields);
    }

private:
    struct Store
    {
        std::string Key;
        std::string Value;
    };

    struct WaitingItem
    {
        unsigned SymbolId;
        std::size_t Field;
        bool IsCall;
    };

    const FunctionState &Function;
    const VariableUses &Uses;
    std::vector<TableField> Fields;
    std::size_t CompleteSize;
    std::vector<std::size_t> FilledSinceComplete;
    const std::string Table;
    std::map<std::string, std::size_t> FieldOfKey;
    std::deque<WaitingItem> Waiting;
    std::set<unsigned> WaitingSymbols;
    std::set<unsigned> OtherTables;
    unsigned NextArrayIndex = 1;

    static bool MentionsAny(const std::string &Text, const std::set<unsigned> &Symbols)
    {
        auto Found = FindSymbols(Text);
        return std::any_of(Found.begin(), Found.end(), [&](unsigned SymbolId) { return Symbols.contains(SymbolId); });
    }

    Result AddWaitingItem(const Statement &Next)
    {
        const unsigned Target = Next.Targets[0];
        const auto &Variable = Function.Program.Symbols[Target];
        bool IsTemporary =
            Uses.IsUsedOnce(Target) && !Variable.MustKeep && !Variable.IsCaptured && Function.IsStable(Target);
        if (!IsTemporary || Next.Text.find(Table) != std::string::npos || MentionsAny(Next.Text, OtherTables) ||
            MentionsAny(Next.Text, WaitingSymbols))
            return Result::Stop;
        Waiting.push_back({Target, Fields.size(), Next.IsCall});
        WaitingSymbols.insert(Target);
        Fields.push_back({"", Next.Text});
        return Result::Take;
    }

    std::optional<Store> ReadStore(const std::string &Text) const
    {
        if (!Text.starts_with(Table))
            return std::nullopt;
        const std::size_t Start = Table.size();
        std::size_t End = Start;
        if (Text.compare(Start, 1, ".") == 0)
        {
            ++End;
            while (End < Text.size() && IsNameCharacter(Text[End]))
                ++End;
        }
        else if (Text.compare(Start, 1, "[") == 0)
        {
            End = FindClosingBracket(Text, Start);
            if (End == std::string::npos)
                return std::nullopt;
            ++End;
        }
        if (Text.compare(End, 3, " = ") != 0)
            return std::nullopt;

        std::string Key = Text.substr(Start, End - Start);
        std::string Value = Text.substr(End + 3);
        if (Key.starts_with('.') && IsIdentifier(Key.substr(1)))
            return Store{Key.substr(1), std::move(Value)};
        if (!Key.starts_with('['))
            return std::nullopt;
        const std::string Inside = Key.substr(1, Key.size() - 2);
        if (!IsLiteral(Inside) || Inside == "nil" || Inside == "{}")
            return std::nullopt;
        return Store{std::move(Key), std::move(Value)};
    }

    bool IsNextWaiting(const std::string &Value) const
    {
        return !Waiting.empty() && Value == SymbolPlaceholder(Waiting.front().SymbolId);
    }

    TableField &TakeNextWaiting()
    {
        auto &Field = Fields[Waiting.front().Field];
        WaitingSymbols.erase(Waiting.front().SymbolId);
        Waiting.pop_front();
        return Field;
    }

    bool AddArrayItem(const Store &Item, const Statement &Next)
    {
        const std::string Digits = Item.Key.substr(1, Item.Key.size() - 2);
        unsigned Index = 0;
        auto [End, Problem] = std::from_chars(Digits.data(), Digits.data() + Digits.size(), Index);
        if (Problem != std::errc{} || End != Digits.data() + Digits.size() || Index != NextArrayIndex)
            return false;

        if (IsNextWaiting(Item.Value))
        {
            bool IsCall = Waiting.front().IsCall;
            auto &Field = TakeNextWaiting();
            if (IsCall && !Next.HasAllValues)
                Field.Value = LimitToOneValue(Field.Value);
        }
        else if (MentionsAny(Item.Value, WaitingSymbols))
            return false;
        else
        {
            bool HasManyValues = Next.IsCall && !Next.HasAllValues;
            AddBeforeWaiting({"", HasManyValues ? LimitToOneValue(Item.Value) : Item.Value});
        }
        ++NextArrayIndex;
        return true;
    }

    void AddBeforeWaiting(TableField Field)
    {
        const std::size_t Position = Waiting.empty() ? Fields.size() : Waiting.front().Field;
        auto MoveUp = [&](std::size_t &Index)
        {
            if (Index >= Position)
                ++Index;
        };
        for (auto &Known : FieldOfKey)
            MoveUp(Known.second);
        for (auto &Item : Waiting)
            MoveUp(Item.Field);
        for (auto &Index : FilledSinceComplete)
            MoveUp(Index);
        Fields.insert(Fields.begin() + std::ptrdiff_t(Position), std::move(Field));
    }

    bool AddNamedField(const Store &Named)
    {
        auto Known = FieldOfKey.find(Named.Key);
        if (IsNextWaiting(Named.Value))
        {
            if (Known != FieldOfKey.end())
                return false;
            FieldOfKey.emplace(Named.Key, Waiting.front().Field);
            TakeNextWaiting().Key = Named.Key;
            return true;
        }
        if (MentionsAny(Named.Value, WaitingSymbols))
            return false;
        if (Known == FieldOfKey.end())
        {
            FieldOfKey.emplace(Named.Key, Fields.size());
            Fields.push_back({Named.Key, Named.Value});
            return true;
        }
        auto &Field = Fields[Known->second];
        if (!Field.Value.empty())
            return false;
        Field.Value = Named.Value;
        if (Known->second < CompleteSize)
            FilledSinceComplete.push_back(Known->second);
        return true;
    }
};

// Putting them into the table

class TableFolder
{
public:
    TableFolder(const FunctionState &Function, const VariableUses &Uses) : Function(Function), Uses(Uses) {}

    bool HasChanged = false;

    void FoldList(StatementList &List)
    {
        for (auto &Current : List)
        {
            FoldList(Current.Body);
            FoldList(Current.ElseBody);
        }
        if (!Function.Settings.PreserveRegisters)
            for (std::size_t Index = List.size(); Index-- > 0;)
                MoveToFirstItem(List, Index);
        StatementEditor Editor(List);
        for (std::size_t Index = 0; Index < Editor.Size(); ++Index)
        {
            Editor.MoveTo(Index + 1);
            if (IsUnchangedConstructor(Editor[Index]))
                FoldTable(Editor, Index);
        }
        List = Editor.Release();
    }

private:
    const FunctionState &Function;
    const VariableUses &Uses;

    bool IsUnchangedConstructor(const Statement &Current) const
    {
        return Current.IsTableConstructor && !Current.HasAllValues && Current.Kind == StatementKind::Assign &&
               Current.Targets.size() == 1 && Function.IsStable(Current.Targets[0]) &&
               TableText(Current.Fields, Function.Settings) == Current.Text;
    }

    void MoveToFirstItem(StatementList &List, std::size_t Index)
    {
        if (List[Index].Text != "{}" || !IsUnchangedConstructor(List[Index]))
            return;
        const unsigned Target = List[Index].Targets[0];
        const auto &Variable = Function.Program.Symbols[Target];
        if (Variable.IsCaptured || Variable.MustKeep)
            return;

        const std::size_t Last = std::min(List.size(), Index + MaxMoveDistance);
        std::size_t Item = Index + 1;
        for (; Item < Last && !MentionsSymbol(List[Item], Target); ++Item)
            if (CanLeave(List[Item]))
                return;
        if (Item == Last || Item == Index + 1 || !List[Item].IsListItem ||
            !List[Item].Text.starts_with(SymbolPlaceholder(Target)))
            return;
        auto First = List.begin() + std::ptrdiff_t(Index);
        std::rotate(First, First + 1, List.begin() + std::ptrdiff_t(Item));
        HasChanged = true;
    }

    static bool CanLeave(const Statement &Current)
    {
        bool Result = false;
        ForEachInside(Current, [&](const Statement &Inner) { Result |= EndsList(Inner.Kind); });
        return Result;
    }

    void FoldTable(StatementEditor &List, std::size_t Index)
    {
        FieldCollector Collector(Function, Uses, List[Index]);
        std::vector<std::size_t> Taken;
        std::size_t CompleteCount = 0;
        bool HasAllValues = false;
        for (std::size_t Next = Index + 1; Next < List.Size(); ++Next)
        {
            auto Result = Collector.Add(List[Next]);
            if (Result == FieldCollector::Result::Stop)
                break;
            if (Result == FieldCollector::Result::Skip)
                continue;
            Taken.push_back(Next);
            if (Collector.IsComplete())
                CompleteCount = Taken.size();
            HasAllValues = List[Next].HasAllValues;
            if (HasAllValues)
                break;
        }
        if (CompleteCount == 0)
            return;

        Taken.resize(CompleteCount);
        for (auto Position = Taken.rbegin(); Position != Taken.rend(); ++Position)
            List.Remove(*Position);
        auto &Constructor = List[Index];
        Constructor.HasAllValues = HasAllValues && Collector.IsComplete();
        Constructor.Fields = Collector.TakeCompleteFields();
        Constructor.Text = TableText(Constructor.Fields, Function.Settings);
        HasChanged = true;
    }
};
}

bool FoldTables(const FunctionState &Function, const VariableUses &Uses, StatementList &Statements)
{
    TableFolder Folder(Function, Uses);
    Folder.FoldList(Statements);
    return Folder.HasChanged;
}
}
