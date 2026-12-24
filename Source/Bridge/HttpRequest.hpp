#pragma once

#include "Socket.hpp"

#include <map>
#include <string>

namespace Astra
{
struct HttpRequest
{
    std::string FirstLine;
    std::map<std::string, std::string> Fields;
};

HttpRequest ReadHttpRequest(Socket &Client);

std::string ToLowercase(std::string Text);

bool HasWord(const std::string &List, const std::string &Word);
}
