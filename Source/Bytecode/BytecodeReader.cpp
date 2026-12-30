#include "ByteReader.hpp"
#include "Bytecode.hpp"
#include "CodeChecks.hpp"
#include "Identifiers.hpp"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace Astra
{
namespace
{
constexpr unsigned ClassVersion = 100;

struct StringEntry
{
    std::string Text;
    std::uint8_t Hash = 0;
    bool IsName = false;
    bool IsUsed = false;
};

std::uint8_t HashName(std::string_view Text)
{
    auto Hash = std::uint32_t(Text.size());
    for (std::size_t Index = Text.size(); Index > 0; --Index)
        Hash ^= (Hash << 5) + (Hash >> 2) + static_cast<unsigned char>(Text[Index - 1]);
    return std::uint8_t(Hash);
}

class ChunkReader
{
public:
    ChunkReader(std::string_view Data, bool IsStrict, bool HasPrivateMembers)
        : Reader(Data), IsStrict(IsStrict), HasPrivateMembers(HasPrivateMembers)
    {
    }

    // The whole file

    Chunk ReadChunk()
    {
        ReadVersion();
        ReadStrings();

        if (Parsed.TypeVersion == 3)
            ReadTypeNames();

        unsigned PrototypeCount = Reader.ReadCount(8);
        if (!PrototypeCount)
            Reader.Fail("missing main prototype");
        Parsed.Prototypes.reserve(PrototypeCount);
        for (unsigned Id = 0; Id < PrototypeCount; ++Id)
            Parsed.Prototypes.push_back(ReadPrototype(Id));

        Parsed.MainPrototype = Reader.ReadVarInt();
        if (Parsed.MainPrototype >= Parsed.Prototypes.size())
            Reader.Fail("main prototype index out of range");
        if (IsStrict && Parsed.MainPrototype + 1 != Parsed.Prototypes.size())
            Reader.Fail("the main prototype is not the last one");
        if (IsStrict)
        {
            CheckMainPrototype();
            CheckStrings();
        }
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
    bool IsStrict;
    bool HasPrivateMembers;
    Chunk Parsed;
    std::vector<StringEntry> Strings;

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
            const unsigned Oldest = IsStrict && Parsed.Version >= 7 ? 3 : 1;
            const unsigned Newest = IsStrict && Parsed.Version < 5 ? 2 : 3;
            if (Parsed.TypeVersion < Oldest || Parsed.TypeVersion > Newest)
                Reader.Fail("unsupported type information version");
        }
    }

    // Strings

    void ReadStrings()
    {
        unsigned Count = Reader.ReadCount();
        Strings.resize(std::size_t(Count) + 1);
        for (unsigned Id = 1; Id <= Count; ++Id)
        {
            StringEntry &Entry = Strings[Id];
            Entry.Text = Reader.ReadBytes(Reader.ReadVarInt());
            Entry.Hash = HashName(Entry.Text);
            Entry.IsName = IsIdentifier(Entry.Text);
        }
    }

    const StringEntry &ReadOptionalString()
    {
        unsigned Id = Reader.ReadVarInt();
        if (Id >= Strings.size())
            Reader.Fail("string index out of range");
        Strings[Id].IsUsed = true;
        return Strings[Id];
    }

    const StringEntry &ReadString()
    {
        const StringEntry &Entry = ReadOptionalString();
        if (&Entry == Strings.data())
            Reader.Fail("missing string");
        return Entry;
    }

    const std::string &ReadName()
    {
        const StringEntry &Entry = ReadString();
        if (IsStrict && !Entry.IsName)
            Reader.Fail("a variable has an impossible name");
        return Entry.Text;
    }

    void ReadTypeNames()
    {
        for (unsigned Previous = 0, Index = Reader.ReadByte(); Index; Previous = Index, Index = Reader.ReadByte())
        {
            if (IsStrict && Index <= Previous)
                Reader.Fail("type names are not in order");
            ReadString();
        }
    }

    void CheckStrings() const
    {
        std::unordered_set<std::string_view> Known(Strings.size());
        for (std::size_t Id = 1; Id < Strings.size(); ++Id)
        {
            if (!Strings[Id].IsUsed)
                Reader.Fail("string " + std::to_string(Id) + " is not used");
            if (!Known.insert(Strings[Id].Text).second)
                Reader.Fail("string " + std::to_string(Id) + " exists twice");
        }
    }

    // Functions

    void CheckMainPrototype() const
    {
        const Prototype &Main = Parsed.Prototypes.back();
        if (Main.UpvalueCount || Main.ParameterCount || !Main.IsVararg || !Main.Name.empty())
            Reader.Fail("the main prototype is not a main function");

        constexpr unsigned MainFlags =
            PrototypeFlag::NativeModule | PrototypeFlag::NativeCold | PrototypeFlag::UsesExport;
        for (const Prototype &Proto : Parsed.Prototypes)
        {
            if (&Proto != &Main && Proto.Flags & MainFlags)
                Reader.Fail("only the main prototype can have this flag");
            if (Proto.Lines.empty() != Main.Lines.empty())
                Reader.Fail("only some prototypes have line numbers");
        }
    }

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
        if (IsStrict && Parsed.Version >= 2 && !Proto.Line)
            Reader.Fail("the line of a prototype is missing");
        const StringEntry &Name = ReadOptionalString();
        if (IsStrict && !Name.Text.empty() && !Name.IsName)
            Reader.Fail("a function has an impossible name");
        Proto.Name = Name.Text;
        if (Reader.ReadFlag())
            ReadLines(Proto);
        if (Reader.ReadFlag())
            ReadDebugNames(Proto);
        if (IsStrict)
        {
            CheckTypeInformation(Proto, Parsed.TypeVersion);
            CheckLines(Proto);
        }
        if (Parsed.Version >= 11)
            ReadFeedback(Proto);

        if (HasSize)
        {
            constexpr std::uint64_t UnusedCostBits = 0x8080808080808080;
            const std::uint64_t Cost = Proto.Flags & PrototypeFlag::Inlinable ? Reader.ReadVarInt64() : 0;
            if (IsStrict && Cost & UnusedCostBits)
                Reader.Fail("invalid cost");
            if (Reader.Position() > Start + Size)
                Reader.Fail("prototype size is too small");
            if (IsStrict && Parsed.Version == ClassVersion && Reader.Position() < Start + Size)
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
            if (IsStrict && Proto.Flags & ~PrototypeFlag::All)
                Reader.Fail("unknown prototype flags");
            if (IsStrict && Proto.Flags & PrototypeFlag::Inlinable && (Parsed.Version < 12 || Proto.UpvalueCount))
                Reader.Fail("this prototype cannot be inlinable");
            Proto.TypeInformation = Reader.ReadBytes(Reader.ReadVarInt());
        }
    }

    void ReadCode(Prototype &Proto)
    {
        unsigned Count = Reader.ReadCount(4);
        if (!Count)
            Reader.Fail("empty prototype");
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
        std::vector<std::string_view> Known;
        Known.reserve(Count);
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            const std::size_t Start = Reader.Position();
            Proto.Constants.push_back(ReadConstant(Proto, PrototypeId));
            const bool CanRepeat = Proto.Constants.back().Kind == ConstantKind::ClassShape;
            if (!CanRepeat)
                Known.push_back(Reader.BytesSince(Start));
        }

        std::ranges::sort(Known);
        if (IsStrict && std::ranges::adjacent_find(Known) != Known.end())
            Reader.Fail("a constant exists twice");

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
            Value.Index = Reader.ReadFlag();
            break;
        case ConstantKind::Number:
            Value.Number = Reader.Read<double>();
            break;
        case ConstantKind::String:
        {
            const StringEntry &Entry = ReadString();
            Value.Text = Entry.Text;
            Value.NameHash = Entry.Hash;
            Value.IsName = Entry.IsName;
            break;
        }
        case ConstantKind::Import:
            Value.Index = Reader.Read<std::uint32_t>();
            break;
        case ConstantKind::Closure:
            Value.Index = Reader.ReadVarInt();
            if (Value.Index >= PrototypeId)
                Reader.Fail("invalid closure prototype reference");
            break;
        case ConstantKind::Vector:
            RequireVersion(5);
            for (double &Component : Value.Vector)
                Component = Reader.Read<float>();
            break;
        case ConstantKind::DoubleVector:
            RequireVersion(13);
            for (double &Component : Value.Vector)
                Component = Reader.Read<double>();
            break;
        case ConstantKind::Integer:
            RequireVersion(8);
            Value.IsNegative = Reader.ReadFlag();
            Value.Integer = Reader.ReadVarInt64();
            break;
        case ConstantKind::Table:
        case ConstantKind::TableWithConstants:
            RequireVersion(Value.Kind == ConstantKind::Table ? 1 : 7);
            ReadTableTemplate(Value, Proto, OwnIndex);
            break;
        case ConstantKind::ClassShape:
            RequireVersion(10);
            ReadClassShape(Value, Proto, OwnIndex);
            break;
        }
        return Value;
    }

    void RequireVersion(unsigned Version) const
    {
        if (IsStrict && Parsed.Version < Version)
            Reader.Fail("this kind of constant requires bytecode version " + std::to_string(Version) + " or newer");
    }

    void ReadTableTemplate(Constant &Value, const Prototype &Proto, unsigned OwnIndex)
    {
        unsigned Count = Reader.ReadCount();
        for (unsigned Entry = 0; Entry < Count; ++Entry)
        {
            unsigned Key = Reader.ReadVarInt();
            int Content = -1;
            if (Value.Kind == ConstantKind::TableWithConstants)
                Content = Reader.Read<std::int32_t>();
            if (Key >= OwnIndex || Content >= int(OwnIndex) || Content < -1 ||
                Proto.Constants[Key].Kind != ConstantKind::String)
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

        Value.PrivateFieldCount = PrivateProperties;
        Value.PrivateMethodCount = PrivateMethods;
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
        if (IsStrict && NameCount < 3 && Value.Index << (2 + 10 * NameCount))
            Reader.Fail("import constant path is too long");
        for (unsigned Name = 0; Name < NameCount; ++Name)
        {
            unsigned Index = (Value.Index >> (20 - 10 * Name)) & 1023;
            if (Index >= Proto.Constants.size() || Proto.Constants[Index].Kind != ConstantKind::String ||
                (IsStrict && !Proto.Constants[Index].IsName))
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
        if (GroupShift > 24)
            Reader.Fail("invalid line info interval");
        Proto.LineGroupShift = GroupShift;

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
            unsigned Smallest = 255;
            for (; Pc < End; ++Pc)
            {
                Smallest = std::min(Smallest, Proto.Lines[std::size_t(Pc)]);
                Proto.Lines[std::size_t(Pc)] += unsigned(GroupLine);
            }
            if (Smallest)
                Reader.Fail("invalid line base");
        }
    }

    void ReadDebugNames(Prototype &Proto)
    {
        unsigned LocalCount = Reader.ReadCount(4);
        Proto.Locals.reserve(LocalCount);
        for (unsigned Index = 0; Index < LocalCount; ++Index)
        {
            DebugLocal Variable;
            Variable.Name = ReadName();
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
            Proto.UpvalueNames.push_back(ReadName());
    }

    void ReadFeedback(Prototype &Proto)
    {
        unsigned Count = Reader.ReadCount(2);
        Proto.Feedback.reserve(Count);
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            const unsigned Kind = Reader.ReadByte();
            const unsigned Value = Reader.ReadVarInt();
            if (Kind == unsigned(FeedbackKind::Construct))
            {
                if (Parsed.Version != ClassVersion || !IsTableTemplate(Proto, Value))
                    Reader.Fail("invalid feedback table");
            }
            else if (Kind != unsigned(FeedbackKind::CallTarget))
                Reader.Fail("unknown feedback slot kind");
            Proto.Feedback.push_back({FeedbackKind(Kind), Value});
        }
    }

    static bool IsTableTemplate(const Prototype &Proto, unsigned Index)
    {
        if (Index >= Proto.Constants.size())
            return false;
        const ConstantKind Kind = Proto.Constants[Index].Kind;
        return Kind == ConstantKind::Table || Kind == ConstantKind::TableWithConstants;
    }
};

// Choosing the encoding

void DecodeWithSettings(Chunk &Parsed, const Options &Settings)
{
    if (Settings.Encoding != OpcodeEncoding::Auto)
    {
        DecodeInstructions(Parsed, Settings.Encoding, Settings);
        return;
    }

    std::string PlainFailure;
    try
    {
        DecodeInstructions(Parsed, OpcodeEncoding::Plain, Settings);
        return;
    }
    catch (const Error &Failure)
    {
        PlainFailure = Failure.what();
    }

    try
    {
        DecodeInstructions(Parsed, OpcodeEncoding::Roblox, Settings);
    }
    catch (const Error &Failure)
    {
        throw Error("Neither opcode encoding validates. Plain: " + PlainFailure + "; Roblox: " + Failure.what());
    }
}

Chunk ReadWithFormat(std::string_view Data, const Options &Settings, bool HasPrivateMembers)
{
    ChunkReader Reader(Data, Settings.StrictChecks, HasPrivateMembers);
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
    if (!CanHaveClasses)
        return ReadWithFormat(Data, Settings, false);

    std::string FirstFailure;
    try
    {
        return ReadWithFormat(Data, Settings, true);
    }
    catch (const Error &Failure)
    {
        FirstFailure = Failure.what();
    }

    try
    {
        return ReadWithFormat(Data, Settings, false);
    }
    catch (const Error &)
    {
        throw Error(FirstFailure);
    }
}
}
