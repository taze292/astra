#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace Astra::Parity
{
struct CanonicalFunction
{
    std::string Header;
    std::string Types;
    std::string Code;
    std::string Constants;
    std::string Children;
    std::string Name;
    std::string DebugInfo;
    std::string Extra;

    bool operator==(const CanonicalFunction &) const = default;
};

struct CanonicalChunk
{
    unsigned Version = 0;
    unsigned TypeVersion = 0;
    unsigned MainFunction = 0;
    std::string UserdataTypes;
    std::vector<CanonicalFunction> Functions;

    bool operator==(const CanonicalChunk &) const = default;
};

class CanonicalError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

CanonicalChunk Canonicalize(std::string_view Bytecode);

std::string FindDifference(const CanonicalChunk &Left, const CanonicalChunk &Right);
}
