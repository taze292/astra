#include "HttpSession.hpp"
#include "BridgeRequest.hpp"

#include <charconv>
#include <future>
#include <iostream>
#include <memory>
#include <syncstream>

namespace Astra
{
namespace
{
constexpr unsigned ReceiveTimeout = 10'000;
constexpr unsigned IdleTimeout = 120'000;

// Reading a request

std::uint64_t ParseSize(const std::string &Text)
{
    std::uint64_t Size = 0;
    const char *TextEnd = Text.data() + Text.size();
    auto [ParsedEnd, Problem] = std::from_chars(Text.data(), TextEnd, Size);
    if (Problem != std::errc{} || ParsedEnd != TextEnd)
        throw Error("The request needs a valid Content-Length");
    return Size;
}

std::string ReadBody(Socket &Client, HttpRequest &Request, std::uint64_t MaxSize)
{
    if (Request.FirstLine != "POST /decompile HTTP/1.1")
        throw Error("Expected POST /decompile HTTP/1.1");
    if (Request.Fields.contains("origin"))
        throw Error("Browser-origin connections are not supported");

    const std::uint64_t Size = ParseSize(Request.Fields["content-length"]);
    if (Size > MaxSize)
        throw Error("The request is too large");
    if (HasWord(Request.Fields["expect"], "100-continue"))
        Client.Send("HTTP/1.1 100 Continue\r\n\r\n");

    std::string Body(std::size_t(Size), '\0');
    Client.Read(Body.data(), Body.size());
    return Body;
}

bool WaitForRequest(Socket &Client)
{
    Client.SetReceiveTimeout(IdleTimeout);
    const bool HasData = Client.WaitForData();
    Client.SetReceiveTimeout(ReceiveTimeout);
    return HasData;
}

// Answering a request

std::string FindReply(const std::string &Body, const Options &Settings, WorkerPool &Workers)
{
    const std::string Id = ReadRequestId(Body);
    auto Task = std::make_shared<std::packaged_task<std::string()>>([&]() { return AnswerRequest(Body, Settings); });
    std::future<std::string> Reply = Task->get_future();
    if (!Workers.Submit(Body.size(), [Task]() { (*Task)(); }))
        return MakeErrorReply(Id, "Astra server queue is full; retry with fewer concurrent requests");
    return Reply.get();
}

void SendReply(Socket &Client, const std::string &Status, const std::string &Body, bool KeepOpen)
{
    Client.Send("HTTP/1.1 " + Status +
                "\r\n"
                "Content-Type: text/plain; charset=utf-8\r\n"
                "Content-Length: " +
                std::to_string(Body.size()) +
                "\r\n"
                "Connection: " +
                (KeepOpen ? "keep-alive" : "close") + "\r\n\r\n" + Body);
}
}

// Running a session

void RunHttpSession(Socket &Client, HttpRequest Request, const Options &Settings, WorkerPool &Workers)
{
    try
    {
        bool KeepOpen = true;
        while (KeepOpen)
        {
            const std::string Body = ReadBody(Client, Request, MaxRequestSize(Settings));
            KeepOpen = !HasWord(Request.Fields["connection"], "close");
            SendReply(Client, "200 OK", FindReply(Body, Settings, Workers), KeepOpen);
            if (!KeepOpen || !WaitForRequest(Client))
                return;
            Request = ReadHttpRequest(Client);
        }
    }
    catch (const std::exception &Failure)
    {
        std::osyncstream(std::cerr) << "astra: " << Failure.what() << '\n';
        SendReply(Client, "400 Bad Request", Failure.what(), false);
    }
}
}
