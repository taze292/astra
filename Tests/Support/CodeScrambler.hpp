#pragma once

#include <cstdint>
#include <string>
#include <vector>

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

// Everything except MoveBlocks is how often it happens, in percent
struct ScrambleSettings
{
    bool MoveBlocks = true;
    unsigned ExtraJumps = 0;
    unsigned DeadJumps = 0;

    unsigned SplitBlocks = 0;
    unsigned InvertedTests = 0;
    unsigned UnreachableBlocks = 0;
    unsigned RepeatedTests = 0;
    unsigned CopiedBlocks = 0;
    unsigned CopiedLoopTests = 0;
    unsigned UnusedValues = 0;
};

struct ScrambleKind
{
    std::string Name;
    ScrambleSettings Settings;
};

// Every kind of change on its own, mixtures, and no change at all
std::vector<ScrambleKind> MakeScrambleKinds();

// Numbers that only added code contains, so finding one in the output means that added code is left
struct AddedNumbers
{
    static constexpr unsigned Test = 30100;
    static constexpr unsigned Unreachable = 31100;
    static constexpr unsigned UnusedValue = 32100;
    static constexpr unsigned Count = 600;
};

bool HasAddedNumber(const std::string &Source, unsigned First);

std::string ScrambleBytecode(const std::string &Bytecode, std::uint32_t Seed, const ScrambleSettings &Settings);
}
