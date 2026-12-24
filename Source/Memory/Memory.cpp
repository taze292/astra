#include "Memory.hpp"

#include <mimalloc.h>

#include <atomic>
#include <cstdlib>
#include <new>

// Choosing between fast and small

namespace Astra
{
namespace
{
std::atomic<bool> IsLowMemory{false};
}

void UseLowMemory(bool IsWanted)
{
    IsLowMemory = IsWanted;
}

bool UsesLowMemory()
{
    return IsLowMemory.load(std::memory_order_relaxed);
}

void ReleaseFreeMemory()
{
    mi_collect(true);
}
}

// Replacing C++'s own memory functions

void *operator new(std::size_t Size)
{
    if (!Astra::UsesLowMemory())
        return mi_new(Size);
    if (void *Memory = std::malloc(Size ? Size : 1))
        return Memory;
    throw std::bad_alloc();
}

void operator delete(void *Memory) noexcept
{
    if (mi_is_in_heap_region(Memory))
        mi_free(Memory);
    else
        std::free(Memory);
}

void operator delete(void *Memory, std::size_t) noexcept
{
    operator delete(Memory);
}
