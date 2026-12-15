#pragma once

#include "engine/BuiltinProcessor.h"
#include "engine/EngineFacade.h"

#include <atomic>

namespace syntra
{
class Metronome final : private juce::AudioIODeviceCallback
{
public:
    explicit Metronome (EngineFacade& engine);
    ~Metronome() override;

    void setEnabled (bool shouldTick);
    bool isEnabled() const noexcept { return enabled; }
    void setMetre (juce::int64 newBeatTicks, int newBeatsPerBar) noexcept;

    void startCountIn (int beats) noexcept;
    void cancelCountIn() noexcept;
    bool isCountInDone() const noexcept { return countInDone.load(); }

    void prepare (double newSampleRate) noexcept;
    void render (float* const* output, int numChannels, int numSamples, const TransportState& transport) SYNTRA_NONBLOCKING;

private:
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* input, int numInputs, float* const* output, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext& deviceContext) override;

    EngineFacade& engine;
    bool enabled = false;
    std::atomic<juce::int64> beatTicks{960};
    std::atomic<int> beatsPerBar{4};
    std::atomic<int> countInRequest{0};
    std::atomic<bool> countInDone{false};
    int countInBeats = 0;
    double sampleRate = 48000.0;
    double position = 0.0;
    juce::int64 activeBeatTicks = 0;
    juce::int64 nextBeat = 0;
    double phase = 0.0;
    double phaseStep = 0.0;
    float level = 0.0f;
    float decay = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Metronome)
};
} // namespace syntra
