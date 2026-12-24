#include "HttpRequest.hpp"

#include <cctype>
#include <sstream>

namespace Astra
{
namespace
{
constexpr std::size_t MaxHeaderSize = 8192;

std::string RemoveOuterSpaces(const std::string &Text)
{
    constexpr const char *Spaces = " \t\r\n";
    std::size_t Start = Text.find_first_not_of(Spaces);
    if (Start == std::string::npos)
        return {};
    return Text.substr(Start, Text.find_last_not_of(Spaces) - Start + 1);
}
}

// Reading a request

HttpRequest ReadHttpRequest(Socket &Client)
{
    std::istringstream Lines(Client.ReadUntil("\r\n\r\n", MaxHeaderSize));
    HttpRequest Request;
    std::string Line;
    std::getline(Lines, Line);
    Request.FirstLine = RemoveOuterSpaces(Line);

    while (std::getline(Lines, Line) && Line != "\r")
    {
        std::size_t Colon = Line.find(':');
        if (Colon == std::string::npos)
            throw Error("Malformed HTTP header");
        std::string Name = ToLowercase(RemoveOuterSpaces(Line.substr(0, Colon)));
        std::string Value = RemoveOuterSpaces(Line.substr(Colon + 1));
        auto [Known, IsNew] = Request.Fields.try_emplace(Name, Value);
        if (!IsNew)
            Known->second += ", " + Value;
    }
    return Request;
}

// Text helpers

std::string ToLowercase(std::string Text)
{
    for (char &Character : Text)
        Character = char(std::tolower(static_cast<unsigned char>(Character)));
    return Text;
}

bool HasWord(const std::string &List, const std::string &Word)
{
    std::istringstream Words(ToLowercase(List));
    std::string Current;
    while (std::getline(Words, Current, ','))
        if (RemoveOuterSpaces(Current) == Word)
            return true;
    return false;
}
}
