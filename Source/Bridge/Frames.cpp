#include "Frames.hpp"

#include <array>

namespace Astra
{
namespace
{
constexpr unsigned LastFrameFlag = 0x80;
constexpr unsigned ReservedFlags = 0x70;
constexpr unsigned TypeBits = 0x0F;
constexpr unsigned MaskFlag = 0x80;
constexpr unsigned SizeBits = 0x7F;

constexpr unsigned SizeInTwoBytes = 126;
constexpr unsigned SizeInEightBytes = 127;

constexpr std::uint64_t MaxControlSize = 125;

bool IsControlFrame(FrameType Type)
{
    return unsigned(Type) >= unsigned(FrameType::Close);
}

std::uint64_t ReadSize(Socket &Client, unsigned HeaderSize)
{
    if (HeaderSize < SizeInTwoBytes)
        return HeaderSize;

    std::array<unsigned char, 8> Bytes{};
    unsigned Count = HeaderSize == SizeInTwoBytes ? 2 : 8;
    Client.Read(Bytes.data(), Count);
    std::uint64_t Size = 0;
    for (unsigned Index = 0; Index < Count; ++Index)
        Size = Size << 8 | Bytes[Index];

    std::uint64_t Smallest = HeaderSize == SizeInTwoBytes ? SizeInTwoBytes : 65536;
    if (Size < Smallest || Size >> 63)
        throw Error("Invalid frame length encoding");
    return Size;
}
}

Frame ReadFrame(Socket &Client, std::uint64_t MaxSize)
{
    std::array<unsigned char, 2> Header{};
    Client.Read(Header.data(), Header.size());
    if (Header[0] & ReservedFlags || !(Header[1] & MaskFlag))
        throw Error("Invalid frame flags or missing client mask");

    Frame Received;
    Received.Type = FrameType(Header[0] & TypeBits);
    Received.IsLast = (Header[0] & LastFrameFlag) != 0;
    std::uint64_t Size = ReadSize(Client, Header[1] & SizeBits);
    if (IsControlFrame(Received.Type) && (!Received.IsLast || Size > MaxControlSize))
        throw Error("Invalid control frame");
    if (Size > MaxSize)
        throw Error("WebSocket message exceeds bytecode size limit");

    std::array<char, 4> Mask{};
    Client.Read(Mask.data(), Mask.size());
    Received.Data.resize(std::size_t(Size));
    Client.Read(Received.Data.data(), Received.Data.size());
    for (std::size_t Index = 0; Index < Received.Data.size(); ++Index)
        Received.Data[Index] ^= Mask[Index % 4];
    return Received;
}

void SendFrame(Socket &Client, FrameType Type, std::string_view Data)
{
    std::string Header(1, char(LastFrameFlag | unsigned(Type)));
    std::uint64_t Size = Data.size();
    unsigned ExtraBytes = Size < SizeInTwoBytes ? 0 : Size <= 65535 ? 2 : 8;
    if (ExtraBytes == 0)
        Header += char(Size);
    else
        Header += char(ExtraBytes == 2 ? SizeInTwoBytes : SizeInEightBytes);
    for (unsigned Byte = ExtraBytes; Byte-- > 0;)
        Header += char(Size >> (Byte * 8));

    Client.Send(Header);
    Client.Send(Data);
}
}
