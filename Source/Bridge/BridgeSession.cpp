#include "BridgeSession.hpp"
#include "BridgeRequest.hpp"
#include "Handshake.hpp"
#include "HttpSession.hpp"

#include <iostream>
#include <syncstream>

namespace Astra
{
namespace
{
constexpr std::size_t MaxOpenRequests = 128;
constexpr unsigned HandshakeTimeout = 10'000;
constexpr unsigned SendTimeout = 10'000;
constexpr unsigned IdleTimeout = 600'000;

constexpr std::string_view NormalClosure("\x03\xe8", 2);

// Working on requests

void Answer(BridgeConnection &Connection, const std::string &Id, const std::string &Request, const Options &Settings)
{
    if (Connection.IsClosed())
        return;
    try
    {
        std::string Reply = AnswerRequest(Request, Settings);
        Connection.FinishRequest(Id);
        Connection.Send(FrameType::Text, Reply);
    }
    catch (const std::exception &Failure)
    {
        Connection.Close();
        std::osyncstream(std::cerr) << "astra: " << Failure.what() << '\n';
    }
}

void StartRequest(const std::shared_ptr<BridgeConnection> &Connection, std::string Request, bool IsBinary,
                  const Options &Settings, WorkerPool &Workers)
{
    std::string Id = ReadRequestId(Request);
    if (IsBinary && !HasRawBytecode(Request))
        throw Error("Binary requests require ASTRA5 metadata");

    switch (Connection->AddRequest(Id))
    {
    case BridgeConnection::AddResult::Added:
        break;
    case BridgeConnection::AddResult::Duplicate:
        throw Error("Duplicate in-flight request ID");
    case BridgeConnection::AddResult::TooMany:
        Connection->Send(FrameType::Text, MakeErrorReply(Id, "Astra pending request limit reached"));
        return;
    }

    std::size_t Size = Request.size();
    bool WasAccepted = Workers.Submit(Size, [Connection, Settings, Id, Request = std::move(Request)]()
                                      { Answer(*Connection, Id, Request, Settings); });
    if (WasAccepted)
        return;
    Connection->FinishRequest(Id);

    Connection->Send(FrameType::Text,
                     MakeErrorReply(Id, "Astra server queue is full; retry with fewer concurrent requests"));
}
}

// The shared connection

void BridgeConnection::Send(FrameType Type, std::string_view Data)
{
    std::lock_guard Lock(SendMutex);
    if (!HasClosed)
        SendFrame(Client, Type, Data);
}

void BridgeConnection::Close()
{
    if (!HasClosed.exchange(true))
        Client.Disconnect();
}

bool BridgeConnection::IsClosed() const
{
    return HasClosed;
}

BridgeConnection::AddResult BridgeConnection::AddRequest(const std::string &Id)
{
    std::lock_guard Lock(RequestMutex);
    if (OpenRequests.contains(Id))
        return AddResult::Duplicate;
    if (OpenRequests.size() >= MaxOpenRequests)
        return AddResult::TooMany;
    OpenRequests.insert(Id);
    return AddResult::Added;
}

void BridgeConnection::FinishRequest(const std::string &Id)
{
    std::lock_guard Lock(RequestMutex);
    OpenRequests.erase(Id);
}

// Running a session

void RunSession(const std::shared_ptr<BridgeConnection> &Connection, const Options &Settings, WorkerPool &Workers)
{
    Socket &Client = Connection->Client;
    Client.SetReceiveTimeout(HandshakeTimeout);
    Client.SetSendTimeout(SendTimeout);
    HttpRequest First = ReadHttpRequest(Client);
    if (First.FirstLine.starts_with("POST "))
    {
        RunHttpSession(Client, std::move(First), Settings, Workers);
        return;
    }

    AcceptHandshake(Client, First);
    Client.SetReceiveTimeout(IdleTimeout);

    const std::uint64_t MaxMessageSize = MaxRequestSize(Settings);

    std::string Message;
    bool IsBinary = false;
    bool IsIncomplete = false;
    while (true)
    {
        Frame Received = ReadFrame(Client, MaxMessageSize - Message.size());
        switch (Received.Type)
        {
        case FrameType::Close:
            if (Received.Data.size() == 1)
                throw Error("Invalid close payload");
            Connection->Send(FrameType::Close, NormalClosure);
            return;
        case FrameType::Ping:
            Connection->Send(FrameType::Pong, Received.Data);
            continue;
        case FrameType::Pong:
            continue;
        case FrameType::Continuation:
        case FrameType::Text:
        case FrameType::Binary:
            break;
        default:
            throw Error("Unsupported WebSocket data opcode");
        }

        bool IsContinuation = Received.Type == FrameType::Continuation;
        if (IsContinuation != IsIncomplete)
            throw Error("Unexpected continuation or data frame");
        if (!IsContinuation)
            IsBinary = Received.Type == FrameType::Binary;
        Message += Received.Data;
        IsIncomplete = !Received.IsLast;
        if (IsIncomplete)
            continue;

        StartRequest(Connection, std::move(Message), IsBinary, Settings, Workers);
        Message = {};
    }
}
}
