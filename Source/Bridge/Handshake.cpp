#include "Handshake.hpp"

#include <windows.h>

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace Astra
{
namespace
{
// The key of the answer

std::string EncodeBase64(std::string_view Data)
{
    constexpr char Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    auto ByteAt = [&](std::size_t Index)
    {
        return Index < Data.size() ? unsigned(static_cast<unsigned char>(Data[Index])) : 0;
    };

    std::string Text;
    for (std::size_t Index = 0; Index < Data.size(); Index += 3)
    {
        unsigned Bits = ByteAt(Index) << 16 | ByteAt(Index + 1) << 8 | ByteAt(Index + 2);
        Text += Alphabet[Bits >> 18 & 63];
        Text += Alphabet[Bits >> 12 & 63];
        Text += Index + 1 < Data.size() ? Alphabet[Bits >> 6 & 63] : '=';
        Text += Index + 2 < Data.size() ? Alphabet[Bits & 63] : '=';
    }
    return Text;
}

std::string MakeAcceptKey(std::string Key)
{
    Key += "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

    BCRYPT_ALG_HANDLE Algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0) < 0)
        throw Error("Cannot initialize WebSocket SHA-1");
    std::array<unsigned char, 20> Hash{};
    NTSTATUS Status = BCryptHash(Algorithm, nullptr, 0, reinterpret_cast<PUCHAR>(Key.data()), ULONG(Key.size()),
                                 Hash.data(), ULONG(Hash.size()));
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    if (Status < 0)
        throw Error("Cannot hash WebSocket handshake");
    return EncodeBase64({reinterpret_cast<const char *>(Hash.data()), Hash.size()});
}

// Checking and answering

bool IsValidKey(const std::string &Key)
{
    auto IsBase64 = [](unsigned char Character)
    {
        return std::isalnum(Character) || Character == '+' || Character == '/';
    };
    return Key.size() == 24 && Key.ends_with("==") && std::all_of(Key.begin(), Key.begin() + 22, IsBase64);
}
}

void AcceptHandshake(Socket &Client, const HttpRequest &Request)
{
    if (Request.FirstLine != "GET /decompile HTTP/1.1")
        throw Error("Expected GET /decompile HTTP/1.1");

    std::map<std::string, std::string> Fields = Request.Fields;
    const std::string Key = Fields["sec-websocket-key"];
    const std::string Host = Fields["host"];
    bool IsWebSocket = IsValidKey(Key) && Fields["sec-websocket-version"] == "13" &&
                       ToLowercase(Fields["upgrade"]) == "websocket" && HasWord(Fields["connection"], "upgrade");
    if (!IsWebSocket || Host.empty())
        throw Error("Invalid WebSocket upgrade");

    if (Fields.contains("origin") && Fields["origin"] != "ws://" + Host)
        throw Error("Browser-origin connections are not supported");

    Client.Send("HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: " +
                MakeAcceptKey(Key) + "\r\n\r\n");
}
}
