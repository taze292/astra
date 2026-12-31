#pragma once

#include <algorithm>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Astra
{
struct RegisterChange
{
    unsigned Node = 0;
    unsigned Register = 0;
    unsigned Value = 0;
};

class RegisterHistory
{
public:
    struct Entry
    {
        unsigned Node = 0;
        unsigned Value = 0;
    };

    struct Write
    {
        unsigned Register = 0;
        unsigned Value = 0;
    };

    RegisterHistory() = default;

    RegisterHistory(const std::vector<RegisterChange> &Changes, std::vector<Write> Writes,
                    std::vector<unsigned> WriteStarts, std::size_t RegisterCount)
        : Starts(RegisterCount + 1), Entries(Changes.size()), Writes(std::move(Writes)),
          WriteStarts(std::move(WriteStarts))
    {
        for (const auto &Change : Changes)
            ++Starts[Change.Register + 1];
        for (std::size_t Register = 0; Register < RegisterCount; ++Register)
            Starts[Register + 1] += Starts[Register];
        std::vector<unsigned> Next(Starts.begin(), Starts.end() - 1);
        for (const auto &Change : Changes)
            Entries[Next[Change.Register]++] = {Change.Node, Change.Value};
    }

    std::size_t RegisterCount() const
    {
        return Starts.empty() ? 0 : Starts.size() - 1;
    }

    std::span<const Entry> EntriesOf(unsigned Register) const
    {
        return std::span(Entries).subspan(Starts[Register], Starts[Register + 1] - Starts[Register]);
    }

    std::span<const Write> WritesAt(unsigned Node) const
    {
        return std::span(Writes).subspan(WriteStarts[Node], WriteStarts[Node + 1] - WriteStarts[Node]);
    }

    unsigned Before(unsigned Node, unsigned Register) const
    {
        const auto Known = EntriesOf(Register);
        const auto Next = std::ranges::upper_bound(Known, Node, {}, &Entry::Node);
        return (Next - 1)->Value;
    }

    unsigned After(unsigned Node, unsigned Register) const
    {
        for (const auto &Written : WritesAt(Node))
            if (Written.Register == Register)
                return Written.Value;
        return Before(Node, Register);
    }

    void CheckPlace(unsigned Node, unsigned Register) const
    {
        if (Node + std::size_t(1) >= WriteStarts.size() || Register >= RegisterCount())
            throw std::out_of_range("invalid vector subscript");
    }

    template <typename Function> void Replace(const Function &NewValue)
    {
        for (unsigned Register = 0; Register < RegisterCount(); ++Register)
            for (unsigned Index = Starts[Register]; Index < Starts[Register + 1]; ++Index)
                Entries[Index].Value = NewValue(Register, Entries[Index].Value);
        for (auto &Written : Writes)
            Written.Value = NewValue(Written.Register, Written.Value);
    }

private:
    std::vector<unsigned> Starts;
    std::vector<Entry> Entries;
    std::vector<Write> Writes;
    std::vector<unsigned> WriteStarts;
};
}
