#pragma once

#include "Statement.hpp"

#include <algorithm>
#include <cstddef>

namespace Astra
{
class StatementEditor
{
public:
    explicit StatementEditor(StatementList &Source)
        : Items(std::move(Source)), GapStart(Items.size()), GapEnd(Items.size())
    {
    }

    std::size_t Size() const
    {
        return Items.size() - (GapEnd - GapStart);
    }

    Statement &operator[](std::size_t Index)
    {
        return Items[Index < GapStart ? Index : Index + (GapEnd - GapStart)];
    }

    void MoveTo(std::size_t Index)
    {
        Index = std::min(Index, Size());
        if (GapStart == GapEnd)
        {
            GapStart = GapEnd = Index;
            return;
        }
        while (GapStart > Index)
            Items[--GapEnd] = std::move(Items[--GapStart]);
        while (GapStart < Index)
            Items[GapStart++] = std::move(Items[GapEnd++]);
    }

    void Remove(std::size_t Index)
    {
        MoveTo(Index);
        Items[GapEnd++] = Statement{};
    }

    StatementList Release()
    {
        MoveTo(Size());
        Items.resize(GapStart);
        return std::move(Items);
    }

private:
    StatementList Items;
    std::size_t GapStart;
    std::size_t GapEnd;
};
}
