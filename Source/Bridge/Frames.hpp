#pragma once

#include "Socket.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace Astra
{
enum class FrameType : unsigned
{
    Continuation = 0,
    Text = 1,
    Binary = 2,
    Close = 8,
    Ping = 9,
    Pong = 10
};

struct Frame
{
    FrameType Type = FrameType::Text;
    bool IsLast = true;
    std::string Data;
};

Frame ReadFrame(Socket &Client, std::uint64_t MaxSize);
void SendFrame(Socket &Client, FrameType Type, std::string_view Data);
}
