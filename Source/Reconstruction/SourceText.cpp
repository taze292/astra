#include "SourceText.hpp"

#include "ExpressionText.hpp"
#include "Identifiers.hpp"
#include "Literals.hpp"

#include <cmath>
#include <numbers>

namespace Astra
{
namespace
{
constexpr unsigned MaxConstantDepth = 32;
constexpr std::size_t MaxFieldsOnOneLine = 3;
constexpr std::size_t MaxLocatorConstants = 5;

std::string ConstantText(const Prototype &Proto, unsigned Index, const Options &Settings, unsigned Depth);

// Text of constants

std::string KeyText(const Prototype &Proto, unsigned KeyIndex, const Options &Settings, unsigned Depth)
{
    const auto &Key = Proto.Constants.at(KeyIndex);
    if (Key.Kind == ConstantKind::String && IsIdentifier(Key.Text))
        return Key.Text;
    return "[" + ConstantText(Proto, KeyIndex, Settings, Depth) + "]";
}

std::string VectorText(const Constant &Value, const Options &Settings)
{
    if (Value.Vector[3] != 0)
        throw Error("Four-component vector constants require a four-component target runtime");
    bool IsSingle = Value.Kind == ConstantKind::Vector;
    std::vector<std::string> Components;
    for (unsigned Axis = 0; Axis < 3; ++Axis)
        Components.push_back(FormatNumber(Value.Vector[Axis], IsSingle));
    return Settings.VectorConstructor + "(" + Join(Components) + ")";
}

std::string TableConstantText(const Prototype &Proto, const Constant &Template, const Options &Settings, unsigned Depth)
{
    std::vector<std::string> Fields;
    for (auto [Key, Value] : Template.Entries)
    {
        std::string ValueText = Value < 0 ? "0" : ConstantText(Proto, unsigned(Value), Settings, Depth);
        Fields.push_back(KeyText(Proto, Key, Settings, Depth) + " = " + ValueText);
    }
    return Fields.empty() ? "{}" : "{ " + Join(Fields) + " }";
}

std::string ConstantText(const Prototype &Proto, unsigned Index, const Options &Settings, unsigned Depth)
{
    if (Depth > MaxConstantDepth)
        throw Error("Constant nesting too deep");

    const auto &Value = Proto.Constants.at(Index);
    switch (Value.Kind)
    {
    case ConstantKind::Nil:
        return "nil";
    case ConstantKind::Boolean:
        return Value.Index ? "true" : "false";
    case ConstantKind::Number:
        if (!Settings.PreserveRegisters && std::abs(Value.Number) == std::numbers::pi)
            return Value.Number < 0 ? "-math.pi" : "math.pi";
        return FormatNumber(Value.Number);
    case ConstantKind::String:
        return QuoteString(Value.Text);
    case ConstantKind::Vector:
    case ConstantKind::DoubleVector:
        return VectorText(Value, Settings);
    case ConstantKind::Integer:
        return "integer.fromstring(" + QuoteString((Value.IsNegative ? "-" : "") + std::to_string(Value.Integer)) + ")";
    case ConstantKind::Table:
    case ConstantKind::TableWithConstants:
        return TableConstantText(Proto, Value, Settings, Depth + 1);
    case ConstantKind::Import:
        return ImportText(Proto, Value.Index, Settings);
    case ConstantKind::ClassShape:
        throw Error("Experimental Luau class constants cannot be represented in the stable Roblox language");
    default:
        throw Error("Constant is not a source literal");
    }
}

bool CanSearchFor(const Constant &Value)
{
    switch (Value.Kind)
    {
    case ConstantKind::Number:
        return !std::isnan(Value.Number);
    case ConstantKind::Boolean:
    case ConstantKind::String:
    case ConstantKind::Import:
    case ConstantKind::Integer:
    case ConstantKind::Vector:
    case ConstantKind::DoubleVector:
        return true;
    default:
        return false;
    }
}
}

// Indentation

std::string Indentation(const Options &Settings, unsigned Level)
{
    if (Settings.UseTabs)
        return std::string(Level, '\t');
    return std::string(Level * Settings.IndentWidth, ' ');
}

std::string IndentLines(std::string Text, const Options &Settings)
{
    ReplaceAll(Text, "\n", "\n" + Indentation(Settings));
    return Text;
}

// Constants and names

std::string ConstantText(const Prototype &Proto, unsigned Index, const Options &Settings)
{
    return ConstantText(Proto, Index, Settings, 0);
}

std::optional<std::string> LoadedLiteral(const Instruction &Instr, const Prototype &Proto, const Options &Settings)
{
    switch (Instr.Op)
    {
    case Opcode::LoadNil:
        return "nil";
    case Opcode::LoadNumber:
        return std::to_string(Instr.D);
    case Opcode::LoadBoolean:
        if (Instr.C)
            return std::nullopt;
        return Instr.B ? "true" : "false";
    case Opcode::LoadConstant:
    case Opcode::LoadConstantExtended:
        break;
    default:
        return std::nullopt;
    }

    unsigned Index = Instr.Op == Opcode::LoadConstant ? unsigned(Instr.D) : Instr.Aux;
    switch (Proto.Constants[Index].Kind)
    {
    case ConstantKind::Nil:
    case ConstantKind::Boolean:
    case ConstantKind::Number:
    case ConstantKind::String:
        return ConstantText(Proto, Index, Settings);
    default:
        return std::nullopt;
    }
}

std::string GlobalText(const Prototype &Proto, unsigned NameIndex)
{
    const auto &Name = Proto.Constants.at(NameIndex).Text;
    return IsIdentifier(Name) ? Name : "getfenv()[" + QuoteString(Name) + "]";
}

std::string MemberText(const std::string &Object, const Prototype &Proto, unsigned NameIndex, const Options &Settings)
{
    const auto &Name = Proto.Constants.at(NameIndex);
    if (Name.Kind == ConstantKind::String && IsIdentifier(Name.Text))
        return Object + "." + Name.Text;
    return Object + "[" + ConstantText(Proto, NameIndex, Settings) + "]";
}

std::string ImportText(const Prototype &Proto, std::uint32_t Path, const Options &Settings)
{
    unsigned NameCount = Path >> 30;
    std::string Text;
    for (unsigned Position = 0; Position < NameCount; ++Position)
    {
        unsigned NameIndex = (Path >> (20 - 10 * Position)) & 1023;
        Text = Position == 0 ? GlobalText(Proto, NameIndex) : MemberText(Text, Proto, NameIndex, Settings);
    }
    return Text;
}

// Tables

std::vector<TableField> TemplateFields(const Prototype &Proto, unsigned TemplateIndex, const Options &Settings)
{
    std::vector<TableField> Fields;
    for (auto [Key, Value] : Proto.Constants.at(TemplateIndex).Entries)
        Fields.push_back({KeyText(Proto, Key, Settings, 0),
                          Value < 0 ? std::string() : ConstantText(Proto, unsigned(Value), Settings)});
    return Fields;
}

std::string TableText(const std::vector<TableField> &Fields, const Options &Settings)
{
    std::vector<std::string> Items;
    bool HasLineBreak = false;
    for (const auto &Field : Fields)
    {
        if (Field.Value.empty())
            continue;
        Items.push_back(Field.Key.empty() ? Field.Value : Field.Key + " = " + Field.Value);
        HasLineBreak |= Field.Value.find('\n') != std::string::npos;
    }
    if (Items.empty())
        return "{}";
    if (Items.size() <= MaxFieldsOnOneLine && !HasLineBreak)
        return "{ " + Join(Items) + " }";

    std::string Text = "{\n";
    for (const auto &Item : Items)
        Text += Indentation(Settings) + IndentLines(Item, Settings) + ",\n";
    return Text + "}";
}

// Locators

std::string GcLocatorText(const Prototype &Proto, const Options &Settings)
{
    std::string Filter = Settings.FilterLineField + " = " + (Proto.Line ? std::to_string(Proto.Line) : "nil");
    if (!Proto.Name.empty())
        Filter += ", Name = " + QuoteString(Proto.Name);

    if (!Proto.Line || Proto.Name.empty())
    {
        std::vector<std::string> Constants;
        const std::size_t ConstantCount = Proto.Constants.size() - Proto.AddedConstants;
        for (unsigned Index = 0; Index < ConstantCount && Constants.size() < MaxLocatorConstants; ++Index)
            if (CanSearchFor(Proto.Constants[Index]))
                Constants.push_back(ConstantText(Proto, Index, Settings));
        Filter += ", Constants = {" + (Constants.empty() ? "" : " " + Join(Constants) + " ") + "}";
    }
    return "filtergc(\"function\", { " + Filter + " }, true)";
}
}
