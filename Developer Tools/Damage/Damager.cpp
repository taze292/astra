#include "Damager.hpp"

#include <algorithm>
#include <iterator>

namespace Astra::Damage
{
namespace
{
constexpr const char *DamageNames[] = {
    "flipped bit",          "changed byte",  "changed bytes", "erased bytes",   "changed instruction", "changed number",
    "swapped instructions", "removed bytes", "added bytes",   "swapped blocks", "mixed files",         "cut off",
    "extra bytes",          "not bytecode",
};
static_assert(std::size(DamageNames) == std::size_t(DamageKind::Count));

using Generator = std::mt19937_64;

std::size_t Pick(Generator &Random, std::size_t Count)
{
    return Count ? std::size_t(Random() % Count) : 0;
}

std::string RandomBytes(Generator &Random, std::size_t Count)
{
    std::string Bytes(Count, '\0');
    for (char &Byte : Bytes)
        Byte = char(Random());
    return Bytes;
}

std::size_t PickField(Generator &Random, const ValidFile &File, auto IsWanted)
{
    const std::size_t Start = Pick(Random, File.Bytes.size());
    for (std::size_t Step = 0; Step < File.Bytes.size(); ++Step)
    {
        const std::size_t Index = (Start + Step) % File.Bytes.size();
        if (IsWanted(File.Fields[Index]))
            return Index;
    }
    return Start;
}

std::string MakeOtherData(Generator &Random, const std::string &Original)
{
    switch (Pick(Random, 7))
    {
    case 0:
        return {};
    case 1:
        return RandomBytes(Random, 1 + Pick(Random, 4000));
    case 2:
        return char(3 + Pick(Random, 12)) + RandomBytes(Random, 1 + Pick(Random, 400));
    case 3:
        return "local Value = 1\nreturn Value\n";
    case 4:
        return "RSB1" + RandomBytes(Random, 4) + "\x28\xb5\x2f\xfd" + RandomBytes(Random, 300);
    case 5:
        return std::string(1 + Pick(Random, 500), char(Pick(Random, 15)));
    default:
        return '\0' + Original.substr(1);
    }
}
}

const char *DamageName(DamageKind Kind)
{
    return DamageNames[unsigned(Kind)];
}

DamagedFile MakeDamage(DamageKind Kind, const ValidFile &Original, const ValidFile &Other, Generator &Random)
{
    std::string Bytes = Original.Bytes;
    const std::size_t Size = Bytes.size();
    const std::size_t Start = Pick(Random, Size);
    const std::size_t Length = 1 + Pick(Random, std::min<std::size_t>(Size - Start, 16));

    switch (Kind)
    {
    case DamageKind::FlippedBit:
        Bytes[Start] = char(Bytes[Start] ^ (1 << Pick(Random, 8)));
        break;
    case DamageKind::ChangedByte:
        Bytes[Start] = char(Random());
        break;
    case DamageKind::ChangedBytes:
        Bytes.replace(Start, Length, RandomBytes(Random, Length));
        break;
    case DamageKind::ErasedBytes:
        Bytes.replace(Start, Length, std::string(Length, Pick(Random, 2) ? '\0' : '\xff'));
        break;
    case DamageKind::ChangedInstruction:
    {
        const std::size_t Index =
            PickField(Random, Original, [](Field Part) { return Part >= Field::Opcode && Part <= Field::Aux; });
        Bytes[Index] = char(Pick(Random, Original.Fields[Index] == Field::Opcode ? 95 : 256));
        break;
    }
    case DamageKind::ChangedNumber:
    {
        const std::size_t Index = PickField(Random, Original, [](Field Part)
                                            { return Part != Field::StringText && Part != Field::ConstantValue; });
        Bytes[Index] = char(Bytes[Index] + (Pick(Random, 2) ? 1 : -1));
        break;
    }
    case DamageKind::SwappedInstructions:
    {
        const std::size_t Index = PickField(Random, Original, [](Field Part) { return Part == Field::Opcode; });
        if (Index + 8 <= Size && Original.Fields[Index + 4] == Field::Opcode)
            std::swap_ranges(Bytes.begin() + std::ptrdiff_t(Index), Bytes.begin() + std::ptrdiff_t(Index + 4),
                             Bytes.begin() + std::ptrdiff_t(Index + 4));
        break;
    }
    case DamageKind::RemovedBytes:
        Bytes.erase(Start, Length);
        break;
    case DamageKind::AddedBytes:
        Bytes.insert(Start, RandomBytes(Random, Length));
        break;
    case DamageKind::SwappedBlocks:
    {
        const std::size_t Second = Pick(Random, Size - Length + 1);
        for (std::size_t Index = 0; Index < Length; ++Index)
            std::swap(Bytes[Start + Index], Bytes[Second + Index]);
        break;
    }
    case DamageKind::MixedFiles:
        Bytes = Bytes.substr(0, Start) + Other.Bytes.substr(std::min(Start, Other.Bytes.size()));
        break;
    case DamageKind::CutOff:
        Bytes.resize(Start);
        break;
    case DamageKind::ExtraBytes:
        Bytes += Pick(Random, 2) ? RandomBytes(Random, 1 + Pick(Random, 40)) : Bytes.substr(Start);
        break;
    case DamageKind::NotBytecode:
        Bytes = MakeOtherData(Random, Bytes);
        break;
    case DamageKind::Count:
        break;
    }

    DamagedFile Result;
    const std::size_t Shared = std::min(Size, Bytes.size());
    Result.FirstByte =
        std::size_t(std::mismatch(Bytes.begin(), Bytes.begin() + std::ptrdiff_t(Shared), Original.Bytes.begin()).first -
                    Bytes.begin());
    Result.FirstField = Result.FirstByte < Size ? Original.Fields[Result.FirstByte] : Field::Trailer;
    Result.Bytes = std::move(Bytes);
    return Result;
}
}
