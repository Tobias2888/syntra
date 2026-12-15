#pragma once

#include "engine/BuiltinProcessor.h"
#include "instruments/InstrumentParameters.h"

#include <array>

namespace syntra
{
class DrumSynth final : public BuiltinProcessor, public PresetInstrument
{
public:
    static inline const juce::String kTypeId{"drumsynth"};
    static constexpr int kNumParameters = 27;
    static constexpr int kNumVoices = 8;

    DrumSynth();

    static juce::StringArray getPresetNames();
    static juce::String createState (int presetIndex);
    juce::StringArray listPresets() const override { return getPresetNames(); }
    void applyPreset (int presetIndex) override;
    const juce::String& getPresetName() const noexcept override { return presetName; }

    double getTailLengthSeconds() const override;
    void prepareToPlay (double newSampleRate, int maxBlockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) SYNTRA_NONBLOCKING override;
    using BuiltinProcessor::processBlock;

protected:
    void saveExtraState (juce::ValueTree& extra) override;
    void loadExtraState (const juce::ValueTree& extra) override;

private:
    static constexpr int kNumChannels = 17;
    static constexpr int kSineSize = 2048;
    static constexpr int kMetalPartials = 6;

    enum class NoiseFilter
    {
        LowPass,
        BandPass,
        HighPass
    };

    struct Settings
    {
        float bodyLevel;
        float bodyFrequency;
        float overtone;
        float sweepAmount;
        float sweepFactor;
        float bodyFactor;
        float click;
        float clickFactor;
        float noiseLevel;
        NoiseFilter noiseFilter;
        float noiseTone;
        float noiseResonance;
        float noiseFactor;
        float noiseWidth;
        int bursts;
        int burstSpacing;
        float burstFactor;
        float metalLevel;
        float metalFrequency;
        float metalTone;
        float metalFactor;
        float ringAmount;
        float drive;
        float keyTracking;
        bool overlaps;
        float velocityAmount;
        float gain;
        float fadeStep;
    };

    struct FilterState
    {
        float first = 0.0f;
        float second = 0.0f;
    };

    struct FilterCoefficients
    {
        float k = 1.4f;
        float a1 = 1.0f;
        float a2 = 0.0f;
        float a3 = 0.0f;
    };

    struct Voice
    {
        bool active = false;
        bool fading = false;
        int key = 60;
        int channel = 1;
        float velocity = 0.0f;
        float bend = 0.0f;
        float pan = 0.0f;
        float fade = 1.0f;
        float body = 0.0f;
        float sweep = 0.0f;
        float click = 0.0f;
        float noise = 0.0f;
        float metal = 0.0f;
        float bodyPhase = 0.0f;
        float overtonePhase = 0.0f;
        std::array<float, kMetalPartials> metalPhases{};
        std::array<FilterState, 2> noiseStates{};
        std::array<FilterState, 2> metalStates{};
        juce::uint32 random = 1;
        int burst = 0;
        int burstCounter = 0;
        juce::uint32 age = 0;
    };

    float parameterValue (size_t index) const noexcept;
    float getDecayFactor (float milliseconds) const noexcept;
    Settings readSettings() const noexcept;
    void handleMidi (const juce::MidiMessage& message, const Settings& settings) noexcept;
    void startVoice (int key, int channel, float velocity, const Settings& settings) noexcept;
    Voice& findFreeVoice() noexcept;
    FilterCoefficients createFilter (float frequency, float resonance) const noexcept;
    static float applyFilter (const FilterCoefficients& coefficients, FilterState& state, float input, NoiseFilter type) noexcept;
    float readSine (float phase) const noexcept;
    void renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start, int numSamples) const noexcept;

    std::array<ParamRef, kNumParameters> parameters{};
    std::array<float, kSineSize + 1> sine{};
    std::array<Voice, kNumVoices> voices{};
    std::array<float, kNumChannels> channelBend{};
    std::array<float, kNumChannels> channelPan{};
    double sampleRate = 48000.0;
    juce::uint32 voiceCounter = 0;
    juce::String presetName;
};
} // namespace syntra
