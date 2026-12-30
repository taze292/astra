#pragma once

#include <cstdint>
#include <string>

namespace Astra::Tests
{
class RandomNumbers
{
public:
    explicit RandomNumbers(std::uint32_t Seed) : State(Seed * 2654435761u + 0x7a2ecf19u) {}

    std::uint32_t Next();
    unsigned Below(unsigned Limit);
    bool Chance(unsigned Percent);

private:
    std::uint32_t State;
};

struct ScrambleSettings
{
    bool MoveBlocks = true;
    unsigned ExtraJumps = 0;
    unsigned DeadJumps = 0;
};

std::string ScrambleBytecode(const std::string &Bytecode, std::uint32_t Seed, const ScrambleSettings &Settings);
}
