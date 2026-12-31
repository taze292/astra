#include "StatementWriter.hpp"

#include "CompoundAssignment.hpp"
#include "ExpressionSimplifier.hpp"
#include "ExpressionText.hpp"
#include "Placeholders.hpp"
#include "SourceText.hpp"
#include "StatementSpacing.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr std::size_t MaxLogicLength = 110;

class StatementWriter
{
public:
    StatementWriter(FunctionState &Function, const Declarations &Plan, std::set<unsigned> &Declared, unsigned Indent)
        : Function(Function), Settings(Function.Settings), Plan(Plan), Declared(Declared), Indent(Indent),
          LineStart(Indentation(Settings, Indent))
    {
    }

    StatementWriter(const StatementWriter &) = delete;

    ~StatementWriter()
    {
        for (unsigned SymbolId : OwnVariables)
            Declared.erase(SymbolId);
    }

    std::string Write(const StatementList &List)
    {
        auto DeclaredBefore = PlaceDeclarations(List);
        auto StartsParagraph = FindParagraphStarts(List, DeclaredBefore, Declared);
        for (std::size_t Index = 0; Index < List.size(); ++Index)
        {
            const auto &Current = List[Index];
            if (Index > 0 && StartsParagraph[Index])
                AddBlankLines(Output, Settings);
            if (auto Found = DeclaredBefore.find(&Current); Found != DeclaredBefore.end())
                WriteDeclarations(Found->second);
            WriteStatement(Current);
            if (EndsList(Current.Kind))
                break;
        }
        Function.Program.SpendOutput(Output.size());
        return std::move(Output);
    }

private:
    FunctionState &Function;
    const Options &Settings;
    const Declarations &Plan;
    std::set<unsigned> &Declared;
    std::vector<unsigned> OwnVariables;
    const unsigned Indent;
    const std::string LineStart;
    std::string Output;

    void WriteLine(const std::string &Text)
    {
        std::size_t Start = 0;
        do
        {
            std::size_t End = std::min(Text.find('\n', Start), Text.size());
            if (Text.find_first_not_of(" \t\r", Start) < End)
            {
                Output += LineStart;
                Output.append(Text, Start, End - Start);
            }
            Output += '\n';
            Start = End + 1;
        } while (Start < Text.size());
    }

    std::string WriteInner(const StatementList &List, const std::vector<unsigned> &LoopVariables, unsigned InnerIndent)
    {
        StatementWriter Inner(Function, Plan, Declared, InnerIndent);
        for (unsigned SymbolId : LoopVariables)
            Inner.Declare(SymbolId);
        return Inner.Write(List);
    }

    // Declarations

    bool Declare(unsigned SymbolId)
    {
        const bool IsNew = Declared.insert(SymbolId).second;
        if (IsNew)
            OwnVariables.push_back(SymbolId);
        return IsNew;
    }

    DeclarationPlaces PlaceDeclarations(const StatementList &List) const
    {
        DeclarationPlaces Result;
        auto Planned = Plan.InList.find(&List);
        if (Planned == Plan.InList.end())
            return Result;
        for (unsigned SymbolId : Planned->second)
        {
            if (Declared.contains(SymbolId))
                continue;
            auto First = std::find_if(List.begin(), List.end(),
                                      [&](const Statement &Current) { return MentionsSymbol(Current, SymbolId); });
            if (First != List.end())
                Result[&*First].push_back(SymbolId);
        }
        return Result;
    }

    void WriteDeclarations(const std::vector<unsigned> &Symbols)
    {
        std::vector<std::string> Names;
        for (unsigned SymbolId : Symbols)
            if (Declare(SymbolId))
                Names.push_back(SymbolPlaceholder(SymbolId));
        if (!Names.empty())
            WriteLine("local " + Join(Names));
    }

    // The kinds of statements

    void WriteStatement(const Statement &Current)
    {
        switch (Current.Kind)
        {
        case StatementKind::Assign:
            WriteAssignment(Current);
            break;
        case StatementKind::Raw:
            if (Current.HasAllValues)
                WriteListEnd(Current);
            else
                WriteRaw(Current);
            break;
        case StatementKind::Function:
            WriteLine(Current.Text);
            break;
        case StatementKind::Class:
            WriteClass(Current);
            break;
        case StatementKind::Return:
            WriteReturn(Current);
            break;
        case StatementKind::Break:
            WriteLine("break");
            break;
        case StatementKind::Continue:
            WriteLine("continue");
            break;
        case StatementKind::If:
            WriteIf(Current);
            break;
        case StatementKind::While:
            WriteBlock("while " + ConditionText(Current) + " do", Current);
            break;
        case StatementKind::For:
            WriteBlock("for " + ForHeader(Current.Text) + " do", Current);
            break;
        case StatementKind::Block:
            WriteBlock("do", Current);
            break;
        }
    }

    void WriteClass(const Statement &Current)
    {
        if (Current.Targets.empty())
        {
            WriteLine(Current.Text);
            return;
        }
        const unsigned SymbolId = Current.Targets[0];
        const std::string Start = Declare(SymbolId) ? "local " : "";
        WriteLine(Start + NameClass(Current.Text, SymbolPlaceholder(SymbolId)));
    }

    void WriteReturn(const Statement &Current)
    {
        if (Current.Text.empty())
        {
            WriteLine("return");
            return;
        }
        const std::string Value = RemovePrefixParentheses(SimplifyList(Current.Text, true));
        const bool IsList = SplitAtOperator(Value, ", ").size() > 1;
        WriteLine("return " + (IsList ? Value : WrapLogic(Value)));
    }

    void WriteAssignment(const Statement &Current)
    {
        std::vector<std::string> Names;
        std::vector<std::string> NewNames;
        for (unsigned SymbolId : Current.Targets)
        {
            Names.push_back(SymbolPlaceholder(SymbolId));
            if (!Declared.contains(SymbolId))
                NewNames.push_back(Names.back());
        }
        const bool IsDeclaration = NewNames.size() == Names.size();
        if (!IsDeclaration && !NewNames.empty())
            WriteLine("local " + Join(NewNames));
        const std::string Start = IsDeclaration ? "local " : "";

        const bool HasOneTarget = Names.size() == 1;
        if (HasOneTarget && IsFunctionValue(Current.Text))
            WriteLine(Start + "function " + Names[0] + Current.Text.substr(std::string_view("function").size()));
        else
        {
            std::string Value = SimplifyList(Current.Text, !HasOneTarget);
            if (HasOneTarget)
                Value = RemoveOuterParentheses(Value);
            WriteLine(Start + AssignmentText(Join(Names), RemovePrefixParentheses(Value), IsDeclaration));
        }
        for (unsigned SymbolId : Current.Targets)
            Declare(SymbolId);
    }

    std::string AssignmentText(const std::string &Target, const std::string &Value, bool IsDeclaration) const
    {
        if (!IsDeclaration && !Settings.PreserveRegisters)
            if (auto Found = FindCompoundValue(Target, Value))
                return Target + " " + Found->Operator + " " + RemoveOuterParentheses(Found->Operand);
        return Target + " = " + WrapLogic(Value, Target);
    }

    void WriteRaw(const Statement &Current)
    {
        std::string Text = RemovePrefixParentheses(SimplifyStatement(Current.Text));
        const std::size_t Equals = Text.find(" = ");
        if (Equals != std::string::npos && IsPrefixExpression(Text.substr(0, Equals)))
        {
            const std::string Target = Text.substr(0, Equals + 3);
            Text = Target + WrapLogic(RemovePrefixParentheses(RemoveOuterParentheses(Text.substr(Equals + 3))), Target);
        }
        const bool LooksLikeCall = Text.starts_with('(') && !Output.empty();
        WriteLine(LooksLikeCall ? ";" + Text : Text);
    }

    void WriteListEnd(const Statement &Current)
    {
        const std::size_t Open = Current.Text.find('[');
        const std::size_t Close = FindClosingBracket(Current.Text, Open);
        const std::string Table = Current.Text.substr(0, Open);
        const std::string FirstIndex = Current.Text.substr(Open + 1, Close - Open - 1);
        const std::string Value = SimplifyList(Current.Text.substr(Close + std::string_view("] = ").size()), true);
        const std::string Values =
            SymbolPlaceholder(Function.Program.AddSymbol("Values", Function.Id, {.MustKeep = true}));
        const std::string InnerStart = Indentation(Settings);

        WriteLine("do");
        WriteLine(InnerStart + "local " + Values + " = table.pack(" + IndentLines(Value, Settings) + ")");
        WriteLine(InnerStart + "table.move(" + Join({Values, "1", Values + ".n", FirstIndex, Table}) + ")");
        WriteLine("end");
    }

    void WriteBlock(const std::string &Header, const Statement &Current)
    {
        WriteLine(Header);
        Output += WriteInner(Current.Body, Current.Targets, Indent + 1);
        WriteLine("end");
    }

    void WriteIf(const Statement &Current)
    {
        WriteLine("if " + ConditionText(Current) + " then");
        Output += WriteInner(Current.Body, {}, Indent + 1);
        const auto &Else = Current.ElseBody;
        auto Planned = Plan.InList.find(&Else);
        const bool NeedsDeclarations = Planned != Plan.InList.end() && !Planned->second.empty();
        if (Else.size() == 1 && Else[0].Kind == StatementKind::If && !NeedsDeclarations)
        {
            std::string Text = WriteInner(Else, {}, Indent);
            Output += LineStart + "else" + Text.substr(LineStart.size());
            return;
        }
        if (!Else.empty())
        {
            WriteLine("else");
            Output += WriteInner(Else, {}, Indent + 1);
        }
        WriteLine("end");
    }

    std::string ConditionText(const Statement &Current) const
    {
        const std::string Text = SimplifyCondition(FormatCondition(Current.Text));
        return Text.starts_with("if ") ? "(" + Text + ")" : WrapLogic(Text);
    }

    std::string WrapLogic(const std::string &Text, const std::string &Before = {}) const
    {
        const std::size_t Length = Function.Program.LengthWithNames(Before + Text) + LineStart.size();
        if (Length <= MaxLogicLength || Text.starts_with("if ") || Text.find('\n') != std::string::npos)
            return Text;
        for (const std::string Operator : {"or ", "and "})
        {
            auto Parts = SplitAtOperator(Text, " " + Operator);
            if (Parts.size() > 1)
                return Join(Parts, "\n" + Indentation(Settings) + Operator);
        }
        return Text;
    }

    static std::string ForHeader(const std::string &Header)
    {
        const std::size_t In = Header.find(" in ");
        const std::size_t Equals = Header.find(" = ");
        if (In < Equals)
        {
            auto Values = SplitAtOperator(SimplifyList(Header.substr(In + 4), true), ", ");
            while (Values.size() > 1 && Values.back() == "nil" && !Values[Values.size() - 2].ends_with(')') &&
                   Values[Values.size() - 2] != "...")
                Values.pop_back();
            return Header.substr(0, In + 4) + Join(Values);
        }
        if (Equals == std::string::npos)
            return Header;
        auto Range = SplitAtOperator(SimplifyList(Header.substr(Equals + 3), false), ", ");
        if (Range.size() == 3 && Range[2] == "1")
            Range.pop_back();
        return Header.substr(0, Equals + 3) + Join(Range);
    }
};
}

std::string WriteStatements(FunctionState &Function, const Declarations &Plan, const StatementList &Statements,
                            std::set<unsigned> &Declared, unsigned Indent)
{
    return StatementWriter(Function, Plan, Declared, Indent).Write(Statements);
}

void AddBlankLines(std::string &Text, const Options &Settings)
{
    if (!Settings.GroupSpacing || Text.empty())
        return;
    const std::size_t LastLineEnd = Text.find_last_not_of('\n');
    const std::size_t Newlines = LastLineEnd == std::string::npos ? Text.size() : Text.size() - LastLineEnd - 1;
    const std::size_t Wanted = Settings.BlankLinesBetweenGroups + std::size_t(1);
    if (Newlines < Wanted)
        Text.append(Wanted - Newlines, '\n');
}
}
