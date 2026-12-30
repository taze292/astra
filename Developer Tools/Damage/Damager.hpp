#pragma once

#include "FieldMap.hpp"

#include <random>
#include <string>
#include <vector>

namespace Astra::Damage
{
enum class DamageKind
{
    FlippedBit,
    ChangedByte,
    ChangedBytes,
    ErasedBytes,
    ChangedInstruction,
    ChangedNumber,
    SwappedInstructions,
    RemovedBytes,
    AddedBytes,
    SwappedBlocks,
    MixedFiles,
    CutOff,
    ExtraBytes,
    NotBytecode,
    Count,
};

const char *DamageName(DamageKind Kind);

struct ValidFile
{
    std::string Name;
    std::string Bytes;
    std::vector<Field> Fields;
};

struct DamagedFile
{
    std::string Bytes;
    Field FirstField = Field::Count;
    std::size_t FirstByte = 0;
};

DamagedFile MakeDamage(DamageKind Kind, const ValidFile &Original, const ValidFile &Other, std::mt19937_64 &Random);
}
