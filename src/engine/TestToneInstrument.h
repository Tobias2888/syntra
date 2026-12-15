#pragma once

#include "engine/BuiltinProcessor.h"

#include <array>

namespace syntra
{
/** A small polyphonic sine instrument used for engine tests and before real instruments exist.
    Deterministic and sample-accurate, so renders are identical for any block size. */
class TestToneInstrument final : public BuiltinProcessor
{
public:
    static inline const juce::String kTypeId{"testtone"};

    TestToneInstrument();

    void prepareToPlay (double sampleRate, int maxBlockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    using BuiltinProcessor::processBlock;

private:
    struct Voice
    {
        int key = -1;
        double phase = 0.0, phaseInc = 0.0;
        float level = 0.0f, velocity = 0.0f;
        bool releasing = false;
    };

    void handleMidi (const juce::MidiMessage&) noexcept;
    void renderVoices (juce::AudioBuffer<float>&, int start, int num) noexcept;

    static constexpr int kNumVoices = 8;
    std::array<Voice, kNumVoices> voices{};
    double sampleRate = 48000.0;
    ParamRef gainParam, attackParam, releaseParam;
};
} // namespace syntra
