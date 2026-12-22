#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace zygote::dsp
{
/** Integer-sample delay line. Capacity is fixed in prepare() (the only allocation).
    push() then read (d) returns the value pushed d pushes ago (d = 0: the value just pushed). */
class DelayLine
{
public:
    void prepare (int maxDelaySamples)
    {
        buffer.assign ((std::size_t) std::max (1, maxDelaySamples + 1), 0.0);
        write = 0;
    }

    void reset() noexcept
    {
        std::fill (buffer.begin(), buffer.end(), 0.0);
        write = 0;
    }

    /** Sets every stored value (e.g. a gain history that must start at 1). */
    void fill (double value) noexcept { std::fill (buffer.begin(), buffer.end(), value); }

    void push (double x) noexcept
    {
        write = (write + 1 == buffer.size()) ? 0 : write + 1;
        buffer[write] = x;
    }

    [[nodiscard]] double read (int delay) const noexcept
    {
        const std::size_t size = buffer.size();
        const auto d = (std::size_t) std::clamp (delay, 0, (int) size - 1);
        return buffer[write >= d ? write - d : write + size - d];
    }

    [[nodiscard]] int capacity() const noexcept { return (int) buffer.size() - 1; }

private:
    std::vector<double> buffer { 0.0 };
    std::size_t write = 0;
};

/** Running maximum over the last W + 1 values (W changeable up to the prepared capacity), with a
    monotonic queue: O(1) amortised per sample, no allocation after prepare(). */
class SlidingMax
{
public:
    void prepare (int maxWindow)
    {
        capacity = (std::size_t) std::max (1, maxWindow + 2);
        values.assign (capacity, 0.0);
        stamps.assign (capacity, 0);
        window = 0;
        reset();
    }

    void reset() noexcept
    {
        head = tail = count = 0;
        time = 0;
    }

    void setWindow (int windowSamples) noexcept { window = (long long) std::clamp (windowSamples, 0, (int) capacity - 2); }
    [[nodiscard]] int getWindow() const noexcept { return (int) window; }

    double process (double v) noexcept
    {
        ++time;
        // A value at or above the current maximum empties the (decreasing) deque and becomes its
        // only entry: the state the general path below reaches, without the loops. This is the
        // common case (idle zeros, rising demands).
        if (count > 0 && values[head] <= v)
        {
            values[head] = v;
            stamps[head] = time;
            tail = (head + 1 == capacity) ? 0 : head + 1;
            count = 1;
            return v;
        }
        while (count > 0 && values[back()] <= v)
        {
            tail = (tail == 0) ? capacity - 1 : tail - 1;
            --count;
        }
        values[tail] = v;
        stamps[tail] = time;
        tail = (tail + 1 == capacity) ? 0 : tail + 1;
        ++count;
        while (stamps[head] < time - window)
        {
            head = (head + 1 == capacity) ? 0 : head + 1;
            --count;
        }
        return values[head];
    }

private:
    [[nodiscard]] std::size_t back() const noexcept { return (tail == 0) ? capacity - 1 : tail - 1; }

    std::vector<double> values { 0.0 };
    std::vector<long long> stamps { 0 };
    std::size_t capacity = 1, head = 0, tail = 0, count = 0;
    long long time = 0, window = 0;
};

/** Lookahead shaping of a gain-reduction demand (dB, >= 0): running maximum over W + 1 samples
    followed by a moving average over W + 1 samples.

    Guarantee (docs/DSP_MATHEMATICS.md section 7.3): if the audio is delayed by W samples, the
    output at time n is >= the demand of the audio sample leaving the delay, d[n - W], because every
    one of the W + 1 averaged maxima covers d[n - W]. A demand is therefore reached in full exactly
    when its sample is output, approached by a linear ramp over the W samples before it, and held
    until the sample has passed. W = 0 is the identity. O(1) per sample; the running sum is
    recomputed exactly once per buffer cycle so rounding cannot drift. */
class HoldAverage
{
public:
    void prepare (int maxWindow)
    {
        max.prepare (maxWindow);
        capacity = (std::size_t) std::max (1, maxWindow + 2);
        ring.assign (capacity, 0.0);
        window = 0;
        reset();
    }

    void reset() noexcept
    {
        max.reset();
        std::fill (ring.begin(), ring.end(), 0.0);
        write = 0;
        sum = 0.0;
        sinceRecompute = 0;
    }

    void setWindow (int windowSamples) noexcept
    {
        const int w = std::clamp (windowSamples, 0, (int) capacity - 2);
        if (w == window)
            return;
        window = w;
        max.setWindow (w);
        recomputeSum();
    }

    [[nodiscard]] int getWindow() const noexcept { return window; }

    double process (double demand) noexcept
    {
        const double m = max.process (demand);
        write = (write + 1 == capacity) ? 0 : write + 1;
        if (window == 0)
        {
            ring[write] = m;
            sum = m;
            return m;
        }
        const std::size_t back = (std::size_t) (window + 1);
        const double leaving = ring[write >= back ? write - back : write + capacity - back];
        ring[write] = m;
        sum += m - leaving;
        if (++sinceRecompute >= capacity)
            recomputeSum();
        return std::max (0.0, sum / (double) (window + 1));
    }

private:
    void recomputeSum() noexcept
    {
        sum = 0.0;
        for (int i = 0; i <= window; ++i)
            sum += ring[(write + capacity - (std::size_t) i) % capacity];
        sinceRecompute = 0;
    }

    SlidingMax max;
    std::vector<double> ring { 0.0 };
    std::size_t capacity = 1, write = 0, sinceRecompute = 0;
    int window = 0;
    double sum = 0.0;
};

} // namespace zygote::dsp
