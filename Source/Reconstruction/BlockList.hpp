#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Astra
{
template <typename Item> class BlockList
{
public:
    std::size_t size() const
    {
        return Count;
    }

    Item &operator[](std::size_t Index)
    {
        return (*Blocks[Index / BlockSize])[Index % BlockSize];
    }

    const Item &operator[](std::size_t Index) const
    {
        return (*Blocks[Index / BlockSize])[Index % BlockSize];
    }

    const Item &at(std::size_t Index) const
    {
        if (Index >= Count)
            throw std::out_of_range("There is no item with this number");
        return (*this)[Index];
    }

    void push_back(Item Added)
    {
        if (Count % BlockSize == 0)
            Blocks.push_back(std::make_unique<Block>());
        (*this)[Count++] = std::move(Added);
    }

private:
    static constexpr std::size_t BlockSize = 64;
    using Block = std::array<Item, BlockSize>;

    std::vector<std::unique_ptr<Block>> Blocks;
    std::size_t Count = 0;
};
}
