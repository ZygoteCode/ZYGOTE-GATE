#pragma once

#include <cstddef>

namespace zygote::test
{
/** Counts heap allocations made on the current thread while a ScopedAllocationCounter is alive.
    The global operator new / delete replacements live in AllocationCounter.cpp. */
class ScopedAllocationCounter
{
public:
    ScopedAllocationCounter() noexcept;
    ~ScopedAllocationCounter() noexcept;

    [[nodiscard]] std::size_t allocations() const noexcept;

    ScopedAllocationCounter (const ScopedAllocationCounter&) = delete;
    ScopedAllocationCounter& operator= (const ScopedAllocationCounter&) = delete;

private:
    std::size_t startCount = 0;
    bool previouslyActive = false;
};

} // namespace zygote::test
