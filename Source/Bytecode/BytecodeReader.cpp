#include "ByteReader.hpp"
#include "Bytecode.hpp"

#include <limits>

namespace Astra
{
namespace
{
constexpr unsigned ClassVersion = 100;

class ChunkReader
{
public:
    ChunkReader(std::string_view Data, bool HasPrivateMembers) : Reader(Data), HasPrivateMembers(HasPrivateMembers) {}

    // The whole file

    Chunk ReadChunk()
    {
        ReadVersion();
        ReadStrings();

        if (Parsed.TypeVersion == 3)
            while (Reader.ReadByte() != 0)
                ReadStringReference();

        unsigned PrototypeCount = Reader.ReadCount(8);
        if (!PrototypeCount)
            Reader.Fail("missing main prototype");
        Parsed.Prototypes.reserve(PrototypeCount);
        for (unsigned Id = 0; Id < PrototypeCount; ++Id)
            Parsed.Prototypes.push_back(ReadPrototype(Id));

        Parsed.MainPrototype = Reader.ReadVarInt();
        if (Parsed.MainPrototype >= Parsed.Prototypes.size())
            Reader.Fail("main prototype index out of range");
        return std::move(Parsed);
    }

    void CheckTrailingBytes(OpcodeEncoding Encoding) const
    {
        constexpr std::size_t RobloxTrailerSize = 24;
        std::size_t Extra = Reader.BytesLeft();
        if (Extra && !(Extra == RobloxTrailerSize && Encoding == OpcodeEncoding::Roblox))
            Reader.Fail("unexpected trailing data (input must be decompressed raw bytecode)");
    }

private:
    ByteReader Reader;
    bool HasPrivateMembers;
    Chunk Parsed;
    std::vector<std::string> Strings;

    void ReadVersion()
    {
        Parsed.Version = Reader.ReadByte();
        if (!Parsed.Version)
            throw Error("Compiler error: " + std::string(Reader.ReadBytes(Reader.BytesLeft())));
        if (Parsed.Version > 14 && Parsed.Version != ClassVersion)
            throw Error("Unsupported bytecode version " + std::to_string(Parsed.Version) +
                        "; expected raw Luau bytecode 1..14 or 100");

        if (Parsed.Version >= 4)
        {
            Parsed.TypeVersion = Reader.ReadByte();
            if (Parsed.TypeVersion < 1 || Parsed.TypeVersion > 3)
                Reader.Fail("unsupported type information version");
        }
    }

    void ReadStrings()
    {
        unsigned Count = Reader.ReadCount();
        Strings.reserve(std::size_t(Count) + 1);
        Strings.emplace_back();
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            unsigned Length = Reader.ReadVarInt();
            Strings.emplace_back(Reader.ReadBytes(Length));
        }
    }

    const std::string &ReadStringReference()
    {
        unsigned Id = Reader.ReadVarInt();
        if (Id >= Strings.size())
            Reader.Fail("string index out of range");
        return Strings[Id];
    }

    // Functions

    Prototype ReadPrototype(unsigned Id)
    {
        bool HasSize = Parsed.Version >= 12;
        unsigned Size = HasSize ? Reader.ReadVarInt() : 0;
        std::size_t Start = Reader.Position();
        if (HasSize && Size > Reader.BytesLeft())
            Reader.Fail("prototype size exceeds input");

        Prototype Proto;
        ReadHeader(Proto);
        ReadCode(Proto);
        ReadConstants(Proto, Id);
        ReadChildren(Proto, Id);
        Proto.Line = Parsed.Version >= 2 ? Reader.ReadVarInt() : 0;
        Proto.Name = ReadStringReference();
        if (Reader.ReadFlag())
            ReadLines(Proto);
        if (Reader.ReadFlag())
            ReadDebugNames(Proto);
        if (Parsed.Version >= 11)
            SkipCallFeedback(Proto);

        if (HasSize)
        {
            if (Proto.Flags & PrototypeFlag::Inlinable)
                Reader.ReadVarInt64();
            if (Reader.Position() > Start + Size)
                Reader.Fail("prototype size is too small");
            if (Parsed.Version == ClassVersion && Reader.Position() < Start + Size)
                Reader.Fail("prototype size is too large");
            Reader.ReadBytes(Start + Size - Reader.Position());
        }
        return Proto;
    }

    void ReadHeader(Prototype &Proto)
    {
        Proto.StackSize = Reader.ReadByte();
        Proto.ParameterCount = Reader.ReadByte();
        Proto.UpvalueCount = Reader.ReadByte();
        Proto.IsVararg = Reader.ReadFlag();
        if (Proto.ParameterCount > Proto.StackSize || Proto.UpvalueCount > 200)
            Reader.Fail("invalid prototype header");

        if (Parsed.Version >= 4)
        {
            Proto.Flags = Reader.ReadByte();
            unsigned TypeInfoSize = Reader.ReadVarInt();
            Reader.ReadBytes(TypeInfoSize);
        }
    }

    void ReadCode(Prototype &Proto)
    {
        unsigned Count = Reader.ReadCount(4);
        Proto.Code.reserve(Count);
        Proto.CodeOffset = Reader.Position();
        for (unsigned Index = 0; Index < Count; ++Index)
            Proto.Code.push_back(Reader.Read<std::uint32_t>());
    }

    // Constants

    void ReadConstants(Prototype &Proto, unsigned PrototypeId)
    {
        unsigned Count = Reader.ReadCount();
        Proto.Constants.reserve(Count);
        for (unsigned Index = 0; Index < Count; ++Index)
            Proto.Constants.push_back(ReadConstant(Proto, PrototypeId));

        for (const auto &Value : Proto.Constants)
            if (Value.Kind == ConstantKind::Import)
                CheckImport(Value, Proto);
    }

    Constant ReadConstant(const Prototype &Proto, unsigned PrototypeId)
    {
        unsigned OwnIndex = unsigned(Proto.Constants.size());

        Constant Value;
        unsigned KindNumber = Reader.ReadByte();
        if (KindNumber >= ConstantKindCount)
            Reader.Fail("unknown constant tag " + std::to_string(KindNumber));
        Value.Kind = ConstantKind(KindNumber);

        switch (Value.Kind)
        {
        case ConstantKind::Nil:
            break;
        case ConstantKind::Boolean:
            Value.Index = Reader.ReadByte();
            break;
        case ConstantKind::Number:
            Value.Number = Reader.Read<double>();
            break;
        case ConstantKind::String:
            Value.Text = ReadStringReference();
            break;
        case ConstantKind::Import:
            Value.Index = Reader.Read<std::uint32_t>();
            break;
        case ConstantKind::Closure:
            Value.Index = Reader.ReadVarInt();
            if (Value.Index >= PrototypeId)
                Reader.Fail("invalid closure prototype reference");
            break;
        case ConstantKind::Vector:
            for (double &Component : Value.Vector)
                Component = Reader.Read<float>();
            break;
        case ConstantKind::DoubleVector:
            if (Parsed.Version < 13)
                Reader.Fail("double-precision vector constant requires bytecode version 13 or newer");
            for (double &Component : Value.Vector)
                Component = Reader.Read<double>();
            break;
        case ConstantKind::Integer:
            Value.IsNegative = Reader.ReadFlag();
            Value.Integer = Reader.ReadVarInt64();
            break;
        case ConstantKind::Table:
        case ConstantKind::TableWithConstants:
            ReadTableTemplate(Value, OwnIndex);
            break;
        case ConstantKind::ClassShape:
            ReadClassShape(Value, Proto, OwnIndex);
            break;
        }
        return Value;
    }

    void ReadTableTemplate(Constant &Value, unsigned OwnIndex)
    {
        unsigned Count = Reader.ReadCount();
        for (unsigned Entry = 0; Entry < Count; ++Entry)
        {
            unsigned Key = Reader.ReadVarInt();
            int Content = -1;
            if (Value.Kind == ConstantKind::TableWithConstants)
                Content = Reader.Read<std::int32_t>();
            if (Key >= OwnIndex || Content >= int(OwnIndex))
                Reader.Fail("invalid table template reference");
            Value.Entries.emplace_back(Key, Content);
        }
    }

    void ReadClassShape(Constant &Value, const Prototype &Proto, unsigned OwnIndex)
    {
        auto IsString = [&](unsigned Index)
        {
            return Index < OwnIndex && Proto.Constants[Index].Kind == ConstantKind::String;
        };

        Value.Index = Reader.ReadVarInt();
        if (!IsString(Value.Index))
            Reader.Fail("invalid class name constant");

        unsigned PrivateProperties = HasPrivateMembers ? Reader.ReadByte() : 0;
        unsigned PrivateMethods = HasPrivateMembers ? Reader.ReadByte() : 0;
        unsigned PropertyCount = Reader.ReadVarInt();
        unsigned MethodCount = Reader.ReadVarInt();
        if (std::uint64_t(PropertyCount) + MethodCount > 1000000)
            Reader.Fail("class shape too large");
        if (PrivateProperties > PropertyCount || PrivateMethods > MethodCount)
            Reader.Fail("invalid number of private class members");

        PropertyCount -= PrivateProperties;
        MethodCount -= PrivateMethods;
        for (unsigned Index = 0; Index < PropertyCount + MethodCount; ++Index)
        {
            unsigned Member = Reader.ReadVarInt();
            if (!IsString(Member))
                Reader.Fail("invalid class member name constant");
            bool IsMethod = Index >= PropertyCount;
            Value.Entries.emplace_back(Member, IsMethod ? 1 : 0);
        }
    }

    void CheckImport(const Constant &Value, const Prototype &Proto) const
    {
        unsigned NameCount = Value.Index >> 30;
        if (!NameCount)
            Reader.Fail("empty import constant path");
        for (unsigned Name = 0; Name < NameCount; ++Name)
        {
            unsigned Index = (Value.Index >> (20 - 10 * Name)) & 1023;
            if (Index >= Proto.Constants.size() || Proto.Constants[Index].Kind != ConstantKind::String)
                Reader.Fail("invalid import constant path");
        }
    }

    // Inner functions and debug information

    void ReadChildren(Prototype &Proto, unsigned PrototypeId)
    {
        unsigned Count = Reader.ReadCount();
        Proto.Children.reserve(Count);
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            unsigned Child = Reader.ReadVarInt();
            if (Child >= PrototypeId)
                Reader.Fail("invalid child prototype reference");
            Proto.Children.push_back(Child);
        }
    }

    void ReadLines(Prototype &Proto)
    {
        unsigned CodeSize = unsigned(Proto.Code.size());
        unsigned GroupShift = Reader.ReadByte();
        if (GroupShift > 31 || !CodeSize)
            Reader.Fail("invalid line info interval");

        std::uint8_t Offset = 0;
        Proto.Lines.reserve(CodeSize);
        for (unsigned Pc = 0; Pc < CodeSize; ++Pc)
        {
            Offset = std::uint8_t(Offset + Reader.ReadByte());
            Proto.Lines.push_back(Offset);
        }

        std::int64_t GroupLine = 0;
        unsigned GroupCount = ((CodeSize - 1) >> GroupShift) + 1;
        for (unsigned Group = 0; Group < GroupCount; ++Group)
        {
            GroupLine += Reader.Read<std::int32_t>();
            if (GroupLine < 0 || GroupLine > std::numeric_limits<int>::max())
                Reader.Fail("invalid line base");
            auto Pc = std::uint64_t(Group) << GroupShift;
            auto End = std::min<std::uint64_t>(CodeSize, (std::uint64_t(Group) + 1) << GroupShift);
            for (; Pc < End; ++Pc)
                Proto.Lines[std::size_t(Pc)] += unsigned(GroupLine);
        }
    }

    void ReadDebugNames(Prototype &Proto)
    {
        unsigned LocalCount = Reader.ReadCount(4);
        Proto.Locals.reserve(LocalCount);
        for (unsigned Index = 0; Index < LocalCount; ++Index)
        {
            DebugLocal Variable;
            Variable.Name = ReadStringReference();
            Variable.StartPc = Reader.ReadVarInt();
            Variable.EndPc = Reader.ReadVarInt();
            Variable.Register = Reader.ReadByte();
            if (Variable.StartPc > Variable.EndPc || Variable.EndPc > Proto.Code.size() ||
                Variable.Register >= Proto.StackSize)
                Reader.Fail("invalid debug local range");
            Proto.Locals.push_back(std::move(Variable));
        }

        unsigned UpvalueCount = Reader.ReadCount();
        if (UpvalueCount != Proto.UpvalueCount)
            Reader.Fail("invalid debug upvalue count");
        Proto.UpvalueNames.reserve(UpvalueCount);
        for (unsigned Index = 0; Index < UpvalueCount; ++Index)
            Proto.UpvalueNames.push_back(ReadStringReference());
    }

    void SkipCallFeedback(const Prototype &Proto)
    {
        unsigned Count = Reader.ReadCount(2);
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            if (Reader.ReadByte() != 0)
                Reader.Fail("unknown feedback slot kind");
            if (Reader.ReadVarInt() >= Proto.Code.size())
                Reader.Fail("invalid feedback PC");
        }
    }
};

// Choosing the encoding

void DecodeWithSettings(Chunk &Parsed, const Options &Settings)
{
    if (Settings.Encoding != OpcodeEncoding::Auto)
    {
        DecodeInstructions(Parsed, Settings.Encoding, Settings.LegacyClassOpcodes);
        return;
    }

    std::string PlainFailure;
    try
    {
        DecodeInstructions(Parsed, OpcodeEncoding::Plain, Settings.LegacyClassOpcodes);
        return;
    }
    catch (const Error &Failure)
    {
        PlainFailure = Failure.what();
    }

    try
    {
        DecodeInstructions(Parsed, OpcodeEncoding::Roblox, Settings.LegacyClassOpcodes);
    }
    catch (const Error &Failure)
    {
        throw Error("Neither opcode encoding validates. Plain: " + PlainFailure + "; Roblox: " + Failure.what());
    }
}

Chunk ReadWithFormat(std::string_view Data, const Options &Settings, bool HasPrivateMembers)
{
    ChunkReader Reader(Data, HasPrivateMembers);
    Chunk Parsed = Reader.ReadChunk();
    DecodeWithSettings(Parsed, Settings);
    Reader.CheckTrailingBytes(Parsed.Encoding);
    return Parsed;
}
}

Chunk ReadBytecode(std::string_view Data, const Options &Settings)
{
    if (Data.size() > Settings.MaxInputBytes)
        throw Error("Input exceeds configured size limit");

    const bool CanHaveClasses = !Data.empty() && std::uint8_t(Data[0]) == ClassVersion;
    if (CanHaveClasses)
    {
        try
        {
            return ReadWithFormat(Data, Settings, true);
        }
        catch (const Error &)
        {
        }
    }
    return ReadWithFormat(Data, Settings, false);
}
}
