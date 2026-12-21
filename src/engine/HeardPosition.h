#pragma once

#include "engine/BuiltinProcessor.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace syntra
{
/** Remembers where the sequencer was in the last samples it produced, so the position that is audible right now can
    be found: with plugin delay compensation, the output lags behind the sequencer by the total latency. Audio thread only.

    The sequencer adds a mark at the start of every block and wherever its position jumps (loops) or its speed changes.
    Marks that continue the previous one at the same speed are skipped, so the history covers a long time. */
class HeardPosition final
{
public:
    void reset() SYNTRA_NONBLOCKING
    {
        count = 0;
        newest = 0;
        samples = 0;
    }

    /** The sequencer is at `tick` `offset` samples after the samples advanced so far, moving `ticksPerSample`. */
    void mark (int offset, double tick, double ticksPerSample) SYNTRA_NONBLOCKING
    {
        const std::int64_t sample = samples + offset;
        if (count > 0)
        {
            const Mark& last = marks[newest];
            const double expected = last.tick + (double) (sample - last.sample) * last.ticksPerSample;
            if (last.ticksPerSample == ticksPerSample && std::abs (expected - tick) < kSameTick)
                return;
        }

        newest = count == 0 ? 0 : (newest + 1) % kNumMarks;
        marks[newest] = {sample, tick, ticksPerSample};
        count = count < kNumMarks ? count + 1 : kNumMarks;
    }

    void advance (int numSamples) SYNTRA_NONBLOCKING { samples += numSamples; }

    /** The position `latency` samples before the end of the samples advanced so far. Before the first heard sample of
        this run it is the position where the run started; without marks it is `fallback`. */
    double getHeardTick (int latency, double fallback) const SYNTRA_NONBLOCKING
    {
        if (count == 0)
            return fallback;

        const std::int64_t target = samples - (latency > 0 ? latency : 0);
        for (int i = 0; i < count; ++i)
        {
            const Mark& m = marks[(newest - i + kNumMarks) % kNumMarks];
            if (m.sample <= target)
                return m.tick + (double) (target - m.sample) * m.ticksPerSample;
        }
        return marks[(newest - count + 1 + kNumMarks) % kNumMarks].tick;
    }

private:
    static constexpr int kNumMarks = 1024;
    static constexpr double kSameTick = 1.0e-3;

    struct Mark
    {
        std::int64_t sample = 0;
        double tick = 0.0;
        double ticksPerSample = 0.0;
    };

    std::array<Mark, kNumMarks> marks{};
    int count = 0;
    int newest = 0;
    std::int64_t samples = 0;
};
} // namespace syntra
