#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace Astra
{
class RegisterTable
{
public:
    RegisterTable() = default;

    RegisterTable(std::size_t NodeCount, std::size_t RegisterCount)
        : RegisterCount(RegisterCount), Items(NodeCount * RegisterCount)
    {
    }

    std::span<unsigned> operator[](std::size_t Node)
    {
        return std::span(Items).subspan(Node * RegisterCount, RegisterCount);
    }

    std::span<const unsigned> operator[](std::size_t Node) const
    {
        return std::span(Items).subspan(Node * RegisterCount, RegisterCount);
    }

    unsigned At(std::size_t Node, std::size_t Register) const
    {
        return Items.at(Node * RegisterCount + Register);
    }

private:
    std::size_t RegisterCount = 0;
    std::vector<unsigned> Items;
};
}
