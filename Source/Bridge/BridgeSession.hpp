#pragma once

#include "Astra/Decompiler.hpp"
#include "Frames.hpp"
#include "Socket.hpp"
#include "WorkerPool.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

namespace Astra
{
class BridgeConnection
{
public:
    explicit BridgeConnection(SOCKET Handle) : Client(Handle) {}

    void Send(FrameType Type, std::string_view Data);
    void Close();
    bool IsClosed() const;

    enum class AddResult
    {
        Added,
        TooMany,
        Duplicate
    };
    AddResult AddRequest(const std::string &Id);
    void FinishRequest(const std::string &Id);

    Socket Client;

private:
    std::mutex SendMutex;
    std::atomic<bool> HasClosed = false;
    std::mutex RequestMutex;
    std::set<std::string> OpenRequests;
};

void RunSession(const std::shared_ptr<BridgeConnection> &Connection, const Options &Settings, WorkerPool &Workers);
}
