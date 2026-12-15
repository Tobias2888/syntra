#pragma once
// Internal to Session A. Plugin delay compensation: fixed stereo delays that line up paths with different latencies.

#include "engine/BuiltinProcessor.h"

#include <vector>

namespace syntra
{
/** A stereo delay of a fixed number of samples. The ring is allocated on the message thread (prepare);
    processing is real-time safe. Mono input (one channel) uses only the left ring. */
struct PdcDelay
{
    int delay = 0;
    int pos = 0;
    std::vector<float> ring; // 2 * delay: left ring, then right ring

    void prepare (int samples)
    {
        delay = juce::jmax (0, samples);
        pos = 0;
        ring.assign ((size_t) delay * 2, 0.0f);
    }

    bool isActive() const noexcept { return delay > 0; }

    /** Takes over the ring of `other` (an older snapshot) if it has the same delay, so audio in flight is kept. */
    void takeOver (PdcDelay& other) noexcept
    {
        if (other.delay == delay && delay > 0)
        {
            ring.swap (other.ring);
            pos = other.pos;
        }
    }

    /** Delays the first `numChannels` (1 or 2) channels of `buffer` in place. */
    void process (juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept SYNTRA_NONBLOCKING
    {
        if (delay <= 0)
            return;
        int p = pos;
        for (int c = 0; c < juce::jmin (2, numChannels); ++c)
        {
            float* data = buffer.getWritePointer (c);
            float* r = ring.data() + (size_t) c * (size_t) delay;
            p = pos;
            for (int i = 0; i < numSamples; ++i)
            {
                const float out = r[p];
                r[p] = data[i];
                data[i] = out;
                if (++p == delay)
                    p = 0;
            }
        }
        pos = p;
    }

    /** Writes the delayed first two channels of `in` into `out` (`in` is left unchanged). */
    void processInto (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, int numSamples) noexcept SYNTRA_NONBLOCKING
    {
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, 0, in, c, 0, numSamples);
        process (out, 2, numSamples);
    }
};
} // namespace syntra
