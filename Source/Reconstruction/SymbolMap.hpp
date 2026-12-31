#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Astra
{
template <typename Value> class SymbolMap
{
public:
    struct Entry
    {
        unsigned SymbolId = 0;
        Value Item = {};
    };

    std::vector<Entry> Entries;

    Value *Find(unsigned SymbolId)
    {
        const unsigned Place = Places.empty() ? 0 : Places[SlotOf(SymbolId)];
        return Place == 0 ? nullptr : &Entries[Place - 1].Item;
    }

    const Value *Find(unsigned SymbolId) const
    {
        return const_cast<SymbolMap *>(this)->Find(SymbolId);
    }

    Value &operator[](unsigned SymbolId)
    {
        if ((Entries.size() + 1) * 2 > Places.size())
            Grow();
        unsigned &Place = Places[SlotOf(SymbolId)];
        if (Place == 0)
        {
            Entries.push_back({SymbolId, Value{}});
            Place = unsigned(Entries.size());
        }
        return Entries[Place - 1].Item;
    }

private:
    static constexpr std::size_t FirstSize = 32;

    std::vector<unsigned> Places;

    std::size_t SlotOf(unsigned SymbolId) const
    {
        constexpr std::uint64_t Spread = 0x9e3779b97f4a7c15;
        const std::size_t Mask = Places.size() - 1;
        std::size_t Slot = ((SymbolId * Spread) >> 32) & Mask;
        while (Places[Slot] != 0 && Entries[Places[Slot] - 1].SymbolId != SymbolId)
            Slot = (Slot + 1) & Mask;
        return Slot;
    }

    void Grow()
    {
        Places.assign(Places.empty() ? FirstSize : Places.size() * 2, 0);
        for (std::size_t Index = 0; Index < Entries.size(); ++Index)
            Places[SlotOf(Entries[Index].SymbolId)] = unsigned(Index + 1);
    }
};
}
