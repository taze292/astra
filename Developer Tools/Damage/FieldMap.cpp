#include "FieldMap.hpp"
#include "ByteReader.hpp"
#include "Bytecode.hpp"

#include <algorithm>
#include <iterator>

namespace Astra::Damage
{
namespace
{
constexpr const char *FieldNames[] = {
    "version",    "string sizes", "string text",   "type names",    "function count", "function size",
    "stack size", "header",       "type info",     "code size",     "opcode",         "operand A",
    "operand B",  "operand C",    "AUX",           "constant kind", "constant value", "constant reference",
    "children",   "line defined", "function name", "lines",         "locals",         "upvalue names",
    "feedback",   "cost",         "main function", "trailer",
};
static_assert(std::size(FieldNames) == std::size_t(Field::Count));

class FieldMapper
{
public:
    explicit FieldMapper(std::string_view Bytecode)
        : Reader(Bytecode), Parsed(ReadBytecode(Bytecode, {})), Fields(Bytecode.size(), Field::Trailer)
    {
    }

    std::vector<Field> Map()
    {
        ReadBytes(Field::Version, Parsed.Version >= 4 ? 2 : 1);
        for (unsigned Count = ReadNumber(Field::Strings); Count; --Count)
            ReadBytes(Field::StringText, ReadNumber(Field::Strings));
        if (Parsed.TypeVersion == 3)
            while (ReadByte(Field::TypeNames))
                ReadNumber(Field::TypeNames);

        ReadNumber(Field::FunctionCount);
        for (const auto &Proto : Parsed.Prototypes)
            MapPrototype(Proto);
        ReadNumber(Field::MainFunction);
        return std::move(Fields);
    }

private:
    ByteReader Reader;
    Chunk Parsed;
    std::vector<Field> Fields;

    void Mark(Field Kind, std::size_t Start)
    {
        std::fill(Fields.begin() + std::ptrdiff_t(Start), Fields.begin() + std::ptrdiff_t(Reader.Position()), Kind);
    }

    unsigned ReadByte(Field Kind)
    {
        const std::size_t Start = Reader.Position();
        const unsigned Value = Reader.ReadByte();
        Mark(Kind, Start);
        return Value;
    }

    void ReadBytes(Field Kind, std::size_t Count)
    {
        const std::size_t Start = Reader.Position();
        Reader.ReadBytes(Count);
        Mark(Kind, Start);
    }

    unsigned ReadNumber(Field Kind)
    {
        const std::size_t Start = Reader.Position();
        const auto Value = unsigned(Reader.ReadVarInt64());
        Mark(Kind, Start);
        return Value;
    }

    // Functions

    void MapPrototype(const Prototype &Proto)
    {
        const std::size_t Size = Parsed.Version >= 12 ? ReadNumber(Field::FunctionSize) : 0;
        const std::size_t End = Reader.Position() + Size;

        ReadByte(Field::StackSize);
        ReadBytes(Field::Header, Parsed.Version >= 4 ? 4 : 3);
        if (Parsed.Version >= 4)
            ReadBytes(Field::TypeInfo, ReadNumber(Field::TypeInfo));

        MapCode(Proto);
        for (unsigned Count = ReadNumber(Field::ConstantKind); Count; --Count)
            MapConstant();
        for (unsigned Count = ReadNumber(Field::Children); Count; --Count)
            ReadNumber(Field::Children);
        if (Parsed.Version >= 2)
            ReadNumber(Field::LineDefined);
        ReadNumber(Field::FunctionName);
        MapDebugInformation(unsigned(Proto.Code.size()));

        if (Parsed.Version >= 11)
            for (unsigned Count = ReadNumber(Field::Feedback); Count; --Count)
            {
                ReadByte(Field::Feedback);
                ReadNumber(Field::Feedback);
            }
        if (Size)
            ReadBytes(Field::Cost, End - Reader.Position());
    }

    void MapCode(const Prototype &Proto)
    {
        ReadNumber(Field::CodeSize);
        const std::size_t Start = Reader.Position();
        ReadBytes(Field::Aux, Proto.Code.size() * 4);
        auto MarkInstruction = [&](unsigned Pc)
        {
            for (unsigned Part = 0; Part < 4; ++Part)
                Fields[Start + Pc * 4 + Part] = Field(unsigned(Field::Opcode) + Part);
        };
        for (const auto &Instr : Proto.Instructions)
        {
            MarkInstruction(Instr.Pc);
            for (unsigned Pc = Instr.NextPc - unsigned(Instr.Captures.size()); Pc < Instr.NextPc; ++Pc)
                MarkInstruction(Pc);
        }
    }

    void MapConstant()
    {
        const auto Kind = ConstantKind(ReadByte(Field::ConstantKind));
        switch (Kind)
        {
        case ConstantKind::Nil:
            break;
        case ConstantKind::Boolean:
            ReadByte(Field::ConstantValue);
            break;
        case ConstantKind::Number:
            ReadBytes(Field::ConstantValue, 8);
            break;
        case ConstantKind::Vector:
            ReadBytes(Field::ConstantValue, 16);
            break;
        case ConstantKind::DoubleVector:
            ReadBytes(Field::ConstantValue, 32);
            break;
        case ConstantKind::Integer:
            ReadByte(Field::ConstantValue);
            ReadNumber(Field::ConstantValue);
            break;
        case ConstantKind::String:
        case ConstantKind::Closure:
            ReadNumber(Field::ConstantReference);
            break;
        case ConstantKind::Import:
            ReadBytes(Field::ConstantReference, 4);
            break;
        case ConstantKind::Table:
        case ConstantKind::TableWithConstants:
            for (unsigned Count = ReadNumber(Field::ConstantReference); Count; --Count)
            {
                ReadNumber(Field::ConstantReference);
                if (Kind == ConstantKind::TableWithConstants)
                    ReadBytes(Field::ConstantReference, 4);
            }
            break;
        case ConstantKind::ClassShape:
            MapClassShape();
            break;
        }
    }

    void MapClassShape()
    {
        ReadNumber(Field::ConstantReference);
        const unsigned PrivateFields = ReadByte(Field::ConstantValue);
        const unsigned PrivateMethods = ReadByte(Field::ConstantValue);
        const unsigned FieldCount = ReadNumber(Field::ConstantValue);
        const unsigned MethodCount = ReadNumber(Field::ConstantValue);
        for (unsigned Count = FieldCount + MethodCount - PrivateFields - PrivateMethods; Count; --Count)
            ReadNumber(Field::ConstantReference);
    }

    void MapDebugInformation(unsigned CodeSize)
    {
        if (ReadByte(Field::Lines))
        {
            const unsigned Shift = ReadByte(Field::Lines);
            ReadBytes(Field::Lines, CodeSize + 4 * std::size_t(((CodeSize - 1) >> Shift) + 1));
        }
        if (ReadByte(Field::Locals))
        {
            for (unsigned Count = ReadNumber(Field::Locals); Count; --Count)
            {
                for (unsigned Part = 0; Part < 3; ++Part)
                    ReadNumber(Field::Locals);
                ReadByte(Field::Locals);
            }
            for (unsigned Count = ReadNumber(Field::UpvalueNames); Count; --Count)
                ReadNumber(Field::UpvalueNames);
        }
    }
};
}

const char *FieldName(Field Kind)
{
    return FieldNames[unsigned(Kind)];
}

std::vector<Field> MapFields(std::string_view Bytecode)
{
    return FieldMapper(Bytecode).Map();
}
}
