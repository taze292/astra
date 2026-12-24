#pragma once

#include "Astra/Decompiler.hpp"

#include <winsock2.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace Astra
{
class Socket
{
public:
    explicit Socket(SOCKET Handle) : Handle(Handle) {}

    ~Socket();
    Socket(const Socket &) = delete;
    Socket &operator=(const Socket &) = delete;

    void Read(void *Data, std::size_t Size);
    std::string ReadUntil(std::string_view Ending, std::size_t MaxSize);
    bool WaitForData();
    void Send(std::string_view Data);

    void SetReceiveTimeout(unsigned Milliseconds);
    void SetSendTimeout(unsigned Milliseconds);

    void Disconnect();

    const SOCKET Handle;
};
}
