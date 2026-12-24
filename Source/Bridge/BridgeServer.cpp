#include "BridgeServer.hpp"
#include "BridgeSession.hpp"

#include <ws2tcpip.h>

#include <iostream>
#include <semaphore>
#include <syncstream>
#include <thread>

namespace Astra
{
namespace
{
constexpr int MaxConnections = 128;

constexpr std::string_view ProtocolError("\x03\xea", 2);

// Starting Windows sockets

class SocketLibrary
{
public:
    SocketLibrary()
    {
        WSADATA Data{};
        if (WSAStartup(MAKEWORD(2, 2), &Data) != 0)
            throw Error("Cannot initialize Winsock");
    }

    ~SocketLibrary()
    {
        WSACleanup();
    }
};

// Accepting connections

struct SharedState
{
    WorkerPool Workers;
    std::counting_semaphore<MaxConnections> FreeConnections{MaxConnections};
};

void Listen(const Socket &Listener, unsigned Port)
{
    if (Listener.Handle == INVALID_SOCKET)
        throw Error("Cannot create listener socket");

    BOOL IsExclusive = TRUE;
    setsockopt(Listener.Handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&IsExclusive),
               sizeof(IsExclusive));

    sockaddr_in Address{};
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(static_cast<unsigned short>(Port));
    if (bind(Listener.Handle, reinterpret_cast<const sockaddr *>(&Address), sizeof(Address)) == SOCKET_ERROR)
        throw Error("Cannot bind 127.0.0.1:" + std::to_string(Port) + " (port may already be in use)");
    if (listen(Listener.Handle, MaxConnections) == SOCKET_ERROR)
        throw Error("Cannot listen on socket");
}

void HandleConnection(const std::shared_ptr<BridgeConnection> &Connection, const Options &Settings, SharedState &Shared)
{
    try
    {
        RunSession(Connection, Settings, Shared.Workers);
    }
    catch (const std::exception &Failure)
    {
        std::osyncstream(std::cerr) << "astra: " << Failure.what() << '\n';
        try
        {
            Connection->Send(FrameType::Close, ProtocolError);
        }
        catch (const std::exception &)
        {
        }
    }
    Connection->Close();
    Shared.FreeConnections.release();
}

void StartConnection(SOCKET Client, const Options &Settings, const std::shared_ptr<SharedState> &Shared)
{
    auto Connection = std::make_shared<BridgeConnection>(Client);
    BOOL NoDelay = TRUE;
    setsockopt(Client, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&NoDelay), sizeof(NoDelay));

    if (!Shared->FreeConnections.try_acquire())
        return;
    try
    {
        std::thread([Connection, Settings, Shared]() { HandleConnection(Connection, Settings, *Shared); }).detach();
    }
    catch (const std::exception &)
    {
        Shared->FreeConnections.release();
        throw;
    }
}
}

// Running the server

int RunBridge(unsigned Port, const Options &Settings, std::string_view Notice)
{
    SocketLibrary Library;
    Socket Listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    Listen(Listener, Port);

    std::cout << "Astra listening at ws://127.0.0.1:" << Port
              << "/decompile (http:// works, too)\nRun Decompile.luau in your executor. Ctrl+C stops the server.\n";
    if (!Notice.empty())
        std::cout << Notice << '\n';
    std::cout << std::flush;

    auto Shared = std::make_shared<SharedState>();
    while (true)
    {
        SOCKET Client = accept(Listener.Handle, nullptr, nullptr);
        if (Client != INVALID_SOCKET)
            StartConnection(Client, Settings, Shared);
        else if (WSAGetLastError() != WSAECONNRESET)
            throw Error("Accept failed");
    }
}
}
