#pragma once

#include "CodeScrambler.hpp"
#include "TestCase.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Astra::Tests
{
struct GraphSettings
{
    const char *Name;
    unsigned MinimumBlocks;
    unsigned MaximumBlocks;
    unsigned JumpDistance;
    unsigned BackwardJumps;
    unsigned Returns;
};

inline constexpr GraphSettings RandomGraphs[] = {
    {"forward", 4, 12, 4, 0, 10},       {"small_loops", 3, 6, 3, 40, 10}, {"local_loops", 6, 16, 4, 25, 5},
    {"many_returns", 6, 14, 6, 25, 25}, {"tangled", 6, 14, 14, 40, 5},    {"large", 24, 60, 8, 20, 4},
};

inline BytecodeCase MakeRandomGraph(const GraphSettings &Settings, std::uint32_t Seed)
{
    enum Register : std::uint8_t
    {
        Hash,
        Fuel,
        Visits,
        Test,
        Limit,
    };

    RandomNumbers Random(Seed);
    Luau::BytecodeBuilder Builder;
    const auto Main = Builder.beginFunction(0);
    auto Number = [&](double Value)
    {
        return std::uint8_t(Builder.addConstantNumber(Value));
    };
    const unsigned BlockCount =
        Settings.MinimumBlocks + Random.Below(Settings.MaximumBlocks - Settings.MinimumBlocks + 1);
    std::vector<std::size_t> Labels(BlockCount + 1);
    std::vector<std::pair<std::size_t, unsigned>> Jumps;
    auto RandomTarget = [&](unsigned Block)
    {
        const unsigned Distance = Random.Below(Settings.JumpDistance) + 1;
        if (Random.Chance(Settings.BackwardJumps))
            return Block + 1 > Distance ? Block + 1 - Distance : 0;
        return std::min(Block + Distance, BlockCount);
    };

    Builder.emitAD(LOP_LOADN, Hash, std::int16_t(1 + Random.Below(900)));
    Builder.emitAD(LOP_LOADN, Fuel, 60);
    Builder.emitAD(LOP_LOADN, Visits, 0);
    for (unsigned Block = 0; Block < BlockCount; ++Block)
    {
        Labels[Block] = Builder.emitLabel();
        Builder.emitABC(LOP_MULK, Hash, Hash, Number(31));
        Builder.emitABC(LOP_ADDK, Hash, Hash, Number(7 + Block));
        Builder.emitABC(LOP_MODK, Hash, Hash, Number(9973));
        if (Random.Chance(50))
            Builder.emitABC(LOP_ADDK, Visits, Visits, Number(1 + Random.Below(5)));
        if (Settings.BackwardJumps)
        {
            Builder.emitABC(LOP_SUBK, Fuel, Fuel, Number(1));
            Jumps.emplace_back(Builder.emitLabel(), BlockCount);
            Builder.emitAD(LOP_JUMPXEQKN, Fuel, 0);
            Builder.emitAux(Number(0));
        }
        if (Random.Chance(Settings.Returns))
        {
            Builder.emitAD(LOP_LOADN, Test, std::int16_t(Block));
            Builder.emitABC(LOP_RETURN, Hash, 5, 0);
            continue;
        }
        if (Random.Chance(80))
        {
            Builder.emitABC(LOP_MODK, Test, Hash, Number(2 + Random.Below(5)));
            Jumps.emplace_back(Builder.emitLabel(), RandomTarget(Block));
            if (Random.Chance(50))
            {
                Builder.emitAD(LOP_JUMPXEQKN, Test, 0);
                Builder.emitAux(Number(0) | (Random.Below(2) << 31));
            }
            else
            {
                Builder.emitAD(Random.Chance(50) ? LOP_JUMPIFLT : LOP_JUMPIFNOTLE, Test, 0);
                Builder.emitAux(Visits);
            }
        }
        Jumps.emplace_back(Builder.emitLabel(), RandomTarget(Block));
        Builder.emitAD(LOP_JUMP, 0, 0);
    }
    Labels[BlockCount] = Builder.emitLabel();
    Builder.emitAD(LOP_LOADN, Test, -1);
    Builder.emitABC(LOP_RETURN, Hash, 5, 0);
    for (auto [From, Target] : Jumps)
        PatchJump(Builder, From, Labels[Target]);
    Builder.endFunction(Limit, 0);
    FinishBytecode(Builder, Main);
    return {std::string("random_graph_") + Settings.Name + "_" + std::to_string(Seed), Builder.getBytecode(), {}};
}
}
