#pragma once

#include "HttpRequest.hpp"

namespace Astra
{
void AcceptHandshake(Socket &Client, const HttpRequest &Request);
}
