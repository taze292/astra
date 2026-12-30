#pragma once

#include "Astra/Decompiler.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace Astra
{
class ByteReader
{
public:
    explicit ByteReader(std::string_view Data) : Data(Data) {}

    std::size_t Position() const
    {
        return Offset;
    }

    std::size_t BytesLeft() const
    {
        return Data.size() - Offset;
    }

    std::string_view BytesSince(std::size_t Start) const
    {
        return Data.substr(Start, Offset - Start);
    }

    [[noreturn]] void Fail(const std::string &Message) const
    {
        throw Error("Byte " + std::to_string(Offset) + ": " + Message);
    }

    std::string_view ReadBytes(std::size_t Count)
    {
        if (Count > BytesLeft())
            Fail("truncated bytecode");
        auto Bytes = Data.substr(Offset, Count);
        Offset += Count;
        return Bytes;
    }

    template <typename Number> Number Read()
    {
        auto Bytes = ReadBytes(sizeof(Number));
        std::array<unsigned char, sizeof(Number)> Buffer{};
        std::memcpy(Buffer.data(), Bytes.data(), sizeof(Number));
        if constexpr (std::endian::native == std::endian::big)
            std::reverse(Buffer.begin(), Buffer.end());
        return std::bit_cast<Number>(Buffer);
    }

    std::uint8_t ReadByte()
    {
        return Read<std::uint8_t>();
    }

    bool ReadFlag()
    {
        const unsigned Value = ReadByte();
        if (Value > 1)
            Fail("expected 0 or 1");
        return Value != 0;
    }

    std::uint64_t ReadVarInt64(unsigned Bits = 64)
    {
        std::uint64_t Value = 0;
        for (unsigned Shift = 0; Shift < Bits; Shift += 7)
        {
            unsigned Byte = ReadByte();
            unsigned UsableBits = std::min(7u, Bits - Shift);
            if ((Byte & 127) >= (1u << UsableBits))
                Fail("overflowing varint");
            Value |= std::uint64_t(Byte & 127) << Shift;
            if (!(Byte & 128))
            {
                if (Shift && !Byte)
                    Fail("varint is longer than necessary");
                return Value;
            }
        }
        Fail("unterminated varint");
    }

    unsigned ReadVarInt()
    {
        return unsigned(ReadVarInt64(32));
    }

    unsigned ReadCount(unsigned MinimumBytesPerItem = 1)
    {
        unsigned Count = ReadVarInt();
        if (Count > 1000000 || Count > BytesLeft() / MinimumBytesPerItem)
            Fail("count exceeds input or allocation limit");
        return Count;
    }

private:
    std::string_view Data;
    std::size_t Offset = 0;
};
}
