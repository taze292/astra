#pragma once

#include "HttpRequest.hpp"
#include "WorkerPool.hpp"

namespace Astra
{
void RunHttpSession(Socket &Client, HttpRequest Request, const Options &Settings, WorkerPool &Workers);
}
