#pragma once

#include "engine/BuiltinProcessor.h"
#include "instruments/InstrumentParameters.h"

#include <array>
#include <atomic>

namespace syntra
{
class Synth final : public BuiltinProcessor, public PresetInstrument
{
public:
    static inline const juce::String kTypeId{"synth"};
    static constexpr int kNumParameters = 38;
    static constexpr int kNumVoices = 16;

    Synth();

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
    static constexpr int kMaxUnison = 7;
    static constexpr int kNumChannels = 17;
    static constexpr int kMaxHeldNotes = 32;
    static constexpr int kSineSize = 2048;

    enum class Wave
    {
        Saw,
        Square,
        Triangle,
        Sine
    };

    enum class FilterType
    {
        Off,
        LowPass12,
        LowPass24,
        HighPass12,
        HighPass24,
        BandPass,
        Notch
    };

    enum class Mode
    {
        Poly,
        Mono,
        Legato
    };

    enum class Stage
    {
        Off,
        Attack,
        Decay,
        Release
    };

    struct EnvelopeSettings
    {
        float attackStep;
        float decayFactor;
        float sustain;
        float releaseFactor;
    };

    struct Envelope
    {
        Stage stage = Stage::Off;
        float level = 0.0f;

        float advance (const EnvelopeSettings& settings) noexcept;
        void release() noexcept;
    };

    struct OscillatorSettings
    {
        Wave wave;
        float ratio;
        float width;
    };

    struct Settings
    {
        std::array<OscillatorSettings, 2> oscillators;
        std::array<float, 4> mix;
        int unison;
        std::array<float, kMaxUnison> unisonRatio;
        std::array<float, kMaxUnison> unisonLeft;
        std::array<float, kMaxUnison> unisonRight;
        FilterType filter;
        float cutoff;
        float resonance;
        float filterEnvelope;
        float filterKey;
        float drive;
        EnvelopeSettings amp;
        EnvelopeSettings filterEnv;
        int lfoWave;
        float lfoStep;
        float lfoPitch;
        float lfoFilter;
        float lfoVolume;
        Mode mode;
        float glideSteps;
        float velocityAmount;
        float gain;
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
        Envelope amp;
        Envelope filter;
        int key = 0;
        int channel = 1;
        bool held = false;
        bool stopping = false;
        float velocity = 0.0f;
        float pitch = 60.0f;
        float targetPitch = 60.0f;
        float glideStep = 0.0f;
        float bend = 0.0f;
        float pan = 0.0f;
        std::array<std::array<float, kMaxUnison>, 2> phases{};
        std::array<std::array<float, kMaxUnison>, 2> steps{};
        std::array<float, 4> mix{};
        float subPhase = 0.0f;
        float subStep = 0.0f;
        float lfoPhase = 0.0f;
        float lfoRandom = 0.0f;
        float tremolo = 1.0f;
        float cutoff = 10.0f;
        juce::uint32 noise = 1;
        int controlCounter = 0;
        juce::uint32 age = 0;
        std::array<FilterCoefficients, 2> coefficients;
        std::array<std::array<FilterState, 2>, 2> filterStates{};
    };

    struct HeldNote
    {
        int key;
        int channel;
        float velocity;
    };

    float parameterValue (size_t index) const noexcept;
    EnvelopeSettings readEnvelope (size_t firstIndex) const noexcept;
    Settings readSettings() const noexcept;
    void handleMidi (const juce::MidiMessage& message, const Settings& settings) noexcept;
    void noteOn (const HeldNote& note, const Settings& settings) noexcept;
    void noteOff (int key, int channel, const Settings& settings) noexcept;
    void releaseAll (bool quickly) noexcept;
    Voice& findFreeVoice() noexcept;
    void startVoice (Voice& voice, const HeldNote& note, const Settings& settings, bool retrigger) noexcept;
    void updateControl (Voice& voice, const Settings& settings) const noexcept;
    void updateFilter (Voice& voice, const Settings& settings, float lfo) const noexcept;
    float advanceLfo (Voice& voice, const Settings& settings) const noexcept;
    float readSine (float phase) const noexcept;
    float readWave (const OscillatorSettings& oscillator, float phase, float step) const noexcept;
    static float applyFilter (const FilterCoefficients& coefficients, FilterState& state, float input, FilterType type) noexcept;
    void renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start, int numSamples) const noexcept;

    std::array<ParamRef, kNumParameters> parameters{};
    std::array<float, kSineSize + 1> sine{};
    std::array<Voice, kNumVoices> voices{};
    std::array<HeldNote, kMaxHeldNotes> heldNotes{};
    std::array<float, kNumChannels> channelBend{};
    std::array<float, kNumChannels> channelPan{};
    int numHeldNotes = 0;
    Mode lastMode = Mode::Poly;
    float lastPitch = -1.0f;
    double sampleRate = 48000.0;
    juce::uint32 voiceCounter = 0;
    juce::String presetName;
};
} // namespace syntra
