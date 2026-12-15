#pragma once

#include <juce_core/juce_core.h>

#include <array>

namespace syntra
{
/** Lock-free, wait-free single-producer/single-consumer queue with fixed capacity.
    push() from one thread, pop() from another. Never allocates after construction. */
template <typename T, int Capacity> class SpscQueue
{
public:
    bool push (const T& value) noexcept
    {
        int start1, size1, start2, size2;
        fifo.prepareToWrite (1, start1, size1, start2, size2);
        if (size1 + size2 == 0)
            return false;
        buffer[(size_t) (size1 > 0 ? start1 : start2)] = value;
        fifo.finishedWrite (1);
        return true;
    }

    bool pop (T& value) noexcept
    {
        int start1, size1, start2, size2;
        fifo.prepareToRead (1, start1, size1, start2, size2);
        if (size1 + size2 == 0)
            return false;
        value = buffer[(size_t) (size1 > 0 ? start1 : start2)];
        fifo.finishedRead (1);
        return true;
    }

    int getNumReady() const noexcept { return fifo.getNumReady(); }
    bool hasSpace() const noexcept { return fifo.getFreeSpace() > 0; }

private:
    juce::AbstractFifo fifo{Capacity};
    std::array<T, (size_t) Capacity> buffer{};
};
} // namespace syntra
