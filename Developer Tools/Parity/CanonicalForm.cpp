#include "CanonicalForm.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace Astra::Parity
{
namespace
{
void AddNumber(std::string &Out, std::uint64_t Value)
{
    do
    {
        const auto Bits = unsigned(Value & 127);
        Value >>= 7;
        Out += char(Bits | (Value ? 128 : 0));
    } while (Value != 0);
}

// Reading bytecode

class CanonicalReader
{
public:
    explicit CanonicalReader(std::string_view Bytecode) : Data(Bytecode) {}

    CanonicalChunk ReadChunk()
    {
        Chunk.Version = ReadByte();
        if (Chunk.Version == 0)
            throw CanonicalError("compile error: " + std::string(Data.substr(1)));
        if (Chunk.Version > 14 && Chunk.Version != 100)
            throw CanonicalError("unsupported bytecode version " + std::to_string(Chunk.Version));
        if (Chunk.Version >= 4)
            Chunk.TypeVersion = ReadByte();

        const std::uint64_t StringCount = ReadNumber();
        for (std::uint64_t Index = 0; Index < StringCount; ++Index)
            Strings.push_back(ReadBytes(ReadNumber()));
        if (Chunk.TypeVersion == 3)
            ReadUserdataTypes();

        const std::uint64_t FunctionCount = ReadNumber();
        for (std::uint64_t Index = 0; Index < FunctionCount; ++Index)
            Chunk.Functions.push_back(ReadFunction());
        Chunk.MainFunction = unsigned(ReadNumber());
        if (Offset != Data.size())
            throw CanonicalError("trailing data");
        return std::move(Chunk);
    }

private:
    std::string_view ReadBytes(std::uint64_t Count)
    {
        if (Count > Data.size() - Offset)
            throw CanonicalError("truncated at byte " + std::to_string(Offset));
        const std::string_view Bytes = Data.substr(Offset, std::size_t(Count));
        Offset += std::size_t(Count);
        return Bytes;
    }

    std::uint8_t ReadByte()
    {
        return std::uint8_t(ReadBytes(1).front());
    }

    std::uint64_t ReadNumber()
    {
        std::uint64_t Value = 0;
        for (unsigned Shift = 0; Shift < 64; Shift += 7)
        {
            const std::uint8_t Byte = ReadByte();
            Value |= std::uint64_t(Byte & 127) << Shift;
            if ((Byte & 128) == 0)
                return Value;
        }
        throw CanonicalError("number without an end at byte " + std::to_string(Offset));
    }

    void CopyBytes(std::string &Out, std::uint64_t Count)
    {
        Out += ReadBytes(Count);
    }

    std::uint8_t CopyByte(std::string &Out)
    {
        const std::uint8_t Byte = ReadByte();
        Out += char(Byte);
        return Byte;
    }

    std::uint64_t CopyNumber(std::string &Out)
    {
        const std::uint64_t Value = ReadNumber();
        AddNumber(Out, Value);
        return Value;
    }

    void CopyString(std::string &Out)
    {
        const std::uint64_t Id = ReadNumber();
        if (Id > Strings.size())
            throw CanonicalError("string reference out of range");
        Out += Id ? '\1' : '\0';
        if (Id == 0)
            return;
        const std::string_view Text = Strings[std::size_t(Id - 1)];
        AddNumber(Out, Text.size());
        Out += Text;
    }

    void ReadUserdataTypes()
    {
        for (std::uint8_t Index = ReadByte(); Index != 0; Index = ReadByte())
        {
            Chunk.UserdataTypes += char(Index);
            CopyString(Chunk.UserdataTypes);
        }
    }

    CanonicalFunction ReadFunction()
    {
        CanonicalFunction Function;
        std::size_t End = 0;
        if (Chunk.Version >= 12)
        {
            const std::uint64_t Size = ReadNumber();
            End = Offset + std::size_t(Size);
        }

        CopyBytes(Function.Header, 4);
        const auto UpvalueCount = std::uint8_t(Function.Header[2]);
        std::uint8_t Flags = 0;
        if (Chunk.Version >= 4)
        {
            Flags = CopyByte(Function.Header);
            CopyBytes(Function.Types, ReadNumber());
        }

        const std::uint64_t WordCount = ReadNumber();
        if (WordCount > Data.size())
            throw CanonicalError("too many instructions");
        CopyBytes(Function.Code, WordCount * 4);
        const std::uint64_t ConstantCount = CopyNumber(Function.Constants);
        for (std::uint64_t Index = 0; Index < ConstantCount; ++Index)
            ReadConstant(Function.Constants);
        const std::uint64_t ChildCount = CopyNumber(Function.Children);
        for (std::uint64_t Index = 0; Index < ChildCount; ++Index)
            CopyNumber(Function.Children);

        if (Chunk.Version >= 2)
            ReadNumber();
        CopyString(Function.Name);
        SkipLines(WordCount);
        ReadDebugInfo(Function.DebugInfo, UpvalueCount);
        ReadExtra(Function.Extra, Flags);
        if (Chunk.Version >= 12 && Offset != End)
            throw CanonicalError("function size mismatch");
        return Function;
    }

    void ReadConstant(std::string &Out)
    {
        const std::uint8_t Kind = CopyByte(Out);
        switch (Kind)
        {
        case 0:
            break;
        case 1:
            CopyByte(Out);
            break;
        case 2:
            CopyBytes(Out, 8);
            break;
        case 3:
            CopyString(Out);
            break;
        case 4:
            CopyBytes(Out, 4);
            break;
        case 5:
        {
            const std::uint64_t KeyCount = CopyNumber(Out);
            for (std::uint64_t Index = 0; Index < KeyCount; ++Index)
                CopyNumber(Out);
            break;
        }
        case 6:
            CopyNumber(Out);
            break;
        case 7:
            CopyBytes(Out, 16);
            break;
        case 8:
        {
            const std::uint64_t KeyCount = CopyNumber(Out);
            for (std::uint64_t Index = 0; Index < KeyCount; ++Index)
            {
                CopyNumber(Out);
                CopyBytes(Out, 4);
            }
            break;
        }
        case 9:
            CopyByte(Out);
            CopyNumber(Out);
            break;
        case 10:
            ReadClassShape(Out);
            break;
        case 11:
            CopyBytes(Out, 32);
            break;
        default:
            throw CanonicalError("unknown constant kind " + std::to_string(Kind));
        }
    }

    void ReadClassShape(std::string &Out)
    {
        CopyNumber(Out);
        const std::uint64_t PrivateFieldCount = CopyByte(Out);
        const std::uint64_t PrivateMethodCount = CopyByte(Out);
        const std::uint64_t FieldCount = CopyNumber(Out);
        const std::uint64_t MethodCount = CopyNumber(Out);
        if (PrivateFieldCount > FieldCount || PrivateMethodCount > MethodCount)
            throw CanonicalError("invalid class");
        const std::uint64_t PublicCount = FieldCount - PrivateFieldCount + MethodCount - PrivateMethodCount;
        for (std::uint64_t Index = 0; Index < PublicCount; ++Index)
            CopyNumber(Out);
    }

    void SkipLines(std::uint64_t WordCount)
    {
        if (ReadByte() == 0)
            return;
        const std::uint8_t Gap = ReadByte();
        if (Gap > 31)
            throw CanonicalError("invalid line information");
        ReadBytes(WordCount);
        const std::uint64_t FullLineCount = WordCount ? ((WordCount - 1) >> Gap) + 1 : 0;
        ReadBytes(FullLineCount * 4);
    }

    void ReadDebugInfo(std::string &Out, unsigned UpvalueCount)
    {
        if (CopyByte(Out) == 0)
            return;
        const std::uint64_t LocalCount = CopyNumber(Out);
        for (std::uint64_t Index = 0; Index < LocalCount; ++Index)
        {
            CopyString(Out);
            CopyNumber(Out);
            CopyNumber(Out);
            CopyByte(Out);
        }
        const std::uint64_t NameCount = CopyNumber(Out);
        if (NameCount != UpvalueCount)
            throw CanonicalError("wrong number of upvalue names");
        for (std::uint64_t Index = 0; Index < NameCount; ++Index)
            CopyString(Out);
    }

    void ReadExtra(std::string &Out, std::uint8_t Flags)
    {
        if (Chunk.Version >= 11)
        {
            const std::uint64_t SlotCount = CopyNumber(Out);
            for (std::uint64_t Index = 0; Index < SlotCount; ++Index)
            {
                CopyByte(Out);
                CopyNumber(Out);
            }
        }
        const std::uint8_t InlinableFlag = 1 << 3;
        if (Chunk.Version >= 12 && (Flags & InlinableFlag))
            CopyNumber(Out);
    }

    std::string_view Data;
    std::size_t Offset = 0;
    std::vector<std::string_view> Strings;
    CanonicalChunk Chunk;
};

// Describing differences

std::string Versus(std::size_t Left, std::size_t Right)
{
    return std::to_string(Left) + " vs " + std::to_string(Right);
}

std::string FindHeaderDifference(const std::string &Left, const std::string &Right)
{
    static const char *const Names[] = {"stack size", "parameters", "upvalues", "vararg", "flags"};
    for (std::size_t Index = 0; Index < std::min({Left.size(), Right.size(), std::size(Names)}); ++Index)
        if (Left[Index] != Right[Index])
            return std::string(" ") + Names[Index] + " " +
                   Versus(std::uint8_t(Left[Index]), std::uint8_t(Right[Index]));
    return {};
}

std::string FindCodeDifference(const std::string &Left, const std::string &Right)
{
    const auto [First, Unused] = std::mismatch(Left.begin(), Left.end(), Right.begin(), Right.end());
    return " word " + std::to_string((First - Left.begin()) / 4) + " (" + Versus(Left.size() / 4, Right.size() / 4) +
           " words)";
}
}

CanonicalChunk Canonicalize(std::string_view Bytecode)
{
    return CanonicalReader(Bytecode).ReadChunk();
}

std::string FindDifference(const CanonicalChunk &Left, const CanonicalChunk &Right)
{
    if (Left.Version != Right.Version || Left.TypeVersion != Right.TypeVersion)
        return "version " + Versus(Left.Version, Right.Version) + ", type version " +
               Versus(Left.TypeVersion, Right.TypeVersion);
    if (Left.UserdataTypes != Right.UserdataTypes)
        return "names of userdata types";
    if (Left.Functions.size() != Right.Functions.size())
        return "number of functions " + Versus(Left.Functions.size(), Right.Functions.size());

    for (std::size_t Index = 0; Index < Left.Functions.size(); ++Index)
    {
        const CanonicalFunction &A = Left.Functions[Index];
        const CanonicalFunction &B = Right.Functions[Index];
        const std::string Where = "function " + std::to_string(Index);
        if (A.Header != B.Header)
            return Where + " header" + FindHeaderDifference(A.Header, B.Header);
        if (A.Types != B.Types)
            return Where + " types";
        if (A.Code != B.Code)
            return Where + " code" + FindCodeDifference(A.Code, B.Code);
        if (A.Constants != B.Constants)
            return Where + " constants";
        if (A.Children != B.Children)
            return Where + " children";
        if (A.Name != B.Name)
            return Where + " name";
        if (A.DebugInfo != B.DebugInfo)
            return Where + " debug information";
        if (A.Extra != B.Extra)
            return Where + " call feedback or cost";
    }
    return Left.MainFunction != Right.MainFunction ? "main function" : "";
}
}
