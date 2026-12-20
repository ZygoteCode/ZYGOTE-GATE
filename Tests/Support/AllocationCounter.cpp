#include "AllocationCounter.h"

#include <cstdlib>
#include <new>

namespace
{
thread_local bool countingActive = false;
thread_local std::size_t allocationCount = 0;

void* allocate (std::size_t size)
{
    if (countingActive)
        ++allocationCount;
    if (size == 0)
        size = 1;
    if (void* p = std::malloc (size))
        return p;
    throw std::bad_alloc();
}

void* allocateAligned (std::size_t size, std::align_val_t alignment)
{
    if (countingActive)
        ++allocationCount;
    if (size == 0)
        size = 1;
#if defined(_MSC_VER)
    if (void* p = _aligned_malloc (size, static_cast<std::size_t> (alignment)))
        return p;
#else
    if (void* p = std::aligned_alloc (static_cast<std::size_t> (alignment), (size + static_cast<std::size_t> (alignment) - 1) & ~(static_cast<std::size_t> (alignment) - 1)))
        return p;
#endif
    throw std::bad_alloc();
}

void freeAligned (void* p) noexcept
{
#if defined(_MSC_VER)
    _aligned_free (p);
#else
    std::free (p);
#endif
}
} // namespace

void* operator new (std::size_t size) { return allocate (size); }
void* operator new[] (std::size_t size) { return allocate (size); }
void* operator new (std::size_t size, const std::nothrow_t&) noexcept
{
    try { return allocate (size); } catch (...) { return nullptr; }
}
void* operator new[] (std::size_t size, const std::nothrow_t&) noexcept
{
    try { return allocate (size); } catch (...) { return nullptr; }
}
void* operator new (std::size_t size, std::align_val_t a) { return allocateAligned (size, a); }
void* operator new[] (std::size_t size, std::align_val_t a) { return allocateAligned (size, a); }

void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept { freeAligned (p); }
void operator delete[] (void* p, std::align_val_t) noexcept { freeAligned (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept { freeAligned (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { freeAligned (p); }

namespace zygote::test
{
ScopedAllocationCounter::ScopedAllocationCounter() noexcept
    : startCount (allocationCount), previouslyActive (countingActive)
{
    countingActive = true;
}

ScopedAllocationCounter::~ScopedAllocationCounter() noexcept
{
    countingActive = previouslyActive;
}

std::size_t ScopedAllocationCounter::allocations() const noexcept
{
    return allocationCount - startCount;
}
} // namespace zygote::test
