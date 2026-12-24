#include "Socket.hpp"

#include <algorithm>

namespace Astra
{
namespace
{
constexpr std::size_t MaxPieceSize = 65536;
constexpr std::size_t PeekSize = 1024;

void SetTimeout(SOCKET Handle, int Option, unsigned Milliseconds)
{
    DWORD Value = Milliseconds;
    setsockopt(Handle, SOL_SOCKET, Option, reinterpret_cast<const char *>(&Value), sizeof(Value));
}
}

Socket::~Socket()
{
    if (Handle != INVALID_SOCKET)
        closesocket(Handle);
}

void Socket::Read(void *Data, std::size_t Size)
{
    char *Position = static_cast<char *>(Data);
    while (Size > 0)
    {
        int Count = recv(Handle, Position, int(std::min(Size, MaxPieceSize)), 0);
        if (Count <= 0)
            throw Error("The connection was closed or timed out");
        Position += Count;
        Size -= std::size_t(Count);
    }
}

std::string Socket::ReadUntil(std::string_view Ending, std::size_t MaxSize)
{
    std::string Text;
    while (!Text.ends_with(Ending))
    {
        char Piece[PeekSize];
        int Count = recv(Handle, Piece, int(PeekSize), MSG_PEEK);
        if (Count <= 0)
            throw Error("The connection was closed or timed out");

        const std::size_t OldSize = Text.size();
        const std::size_t SearchStart = OldSize < Ending.size() ? 0 : OldSize - Ending.size() + 1;
        Text.append(Piece, std::size_t(Count));
        const std::size_t Found = Text.find(Ending, SearchStart);
        if (Found != std::string::npos)
            Text.resize(Found + Ending.size());
        if (Text.size() > MaxSize)
            throw Error("The HTTP header is too large");
        Read(Piece, Text.size() - OldSize);
    }
    return Text;
}

bool Socket::WaitForData()
{
    char Character;
    return recv(Handle, &Character, 1, MSG_PEEK) > 0;
}

void Socket::Send(std::string_view Data)
{
    while (!Data.empty())
    {
        int Count = send(Handle, Data.data(), int(std::min(Data.size(), MaxPieceSize)), 0);
        if (Count <= 0)
            throw Error("Cannot send an answer; the connection was closed");
        Data.remove_prefix(std::size_t(Count));
    }
}

void Socket::SetReceiveTimeout(unsigned Milliseconds)
{
    SetTimeout(Handle, SO_RCVTIMEO, Milliseconds);
}

void Socket::SetSendTimeout(unsigned Milliseconds)
{
    SetTimeout(Handle, SO_SNDTIMEO, Milliseconds);
}

void Socket::Disconnect()
{
    shutdown(Handle, SD_BOTH);
}
}
