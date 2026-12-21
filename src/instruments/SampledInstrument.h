#pragma once

#include "engine/BuiltinProcessor.h"
#include "instruments/InstrumentParameters.h"
#include "instruments/KeySounds.h"
#include "instruments/SampleProgram.h"

#include <array>
#include <atomic>

namespace syntra
{
class SampledInstrument final : public BuiltinProcessor, public PresetInstrument
{
public:
    static inline const juce::String kTypeId{"multisampler"};
    static constexpr int kNumParameters = 8;

    SampledInstrument();

    static juce::String createState (int bank, int program);
    static juce::String createState (const KeySounds& sounds);
    static int readBank (const juce::String& state);
    static int readProgram (const juce::String& state);
    void setProgram (int newBank, int newProgram);
    void setKeySounds (const KeySounds& sounds);
    const std::optional<KeySounds>& getKeySounds() const noexcept { return keySounds; }
    void reload();
    bool isLoaded() const noexcept override { return published.load() != nullptr; }
    int getBank() const noexcept { return bank; }
    int getProgramNumber() const noexcept { return program; }

    juce::StringArray listPresets() const override;
    juce::String getPresetGroup (int presetIndex) const override;
    void applyPreset (int presetIndex) override;
    const juce::String& getPresetName() const noexcept override { return presetName; }

    bool canStartInsideNote() const noexcept override { return true; }
    double getTailLengthSeconds() const override;
    void prepareToPlay (double newSampleRate, int maxBlockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) SYNTRA_NONBLOCKING override;
    using BuiltinProcessor::processBlock;

protected:
    void saveExtraState (juce::ValueTree& extra) override;
    void loadExtraState (const juce::ValueTree& extra) override;

private:
    static int readSetting (const juce::String& state, const juce::Identifier& name);
    static constexpr int kNumVoices = 96;
    static constexpr int kNumChannels = 17;

    struct Settings
    {
        float gain;
        float pitch;
        float fadeSamples;
        float releaseFactor;
        float tone;
        float vibrato;
        float velocityAmount;
        float reverb;
    };

    struct Envelope
    {
        enum class Stage
        {
            Delay,
            Attack,
            Hold,
            Decay,
            Sustain,
            Release,
            Off
        };

        void start (const ProgramEnvelope& envelope, int key, double sampleRate, bool usesDecibels) noexcept;
        void release (float samples) noexcept;
        void advance (float samples) noexcept;

        Stage stage = Stage::Off;
        bool isVolume = true;
        float level = 0.0f;
        float stageLeft = 0.0f;
        float attack = 0.0f;
        float hold = 0.0f;
        float decayRate = 0.0f;
        float sustain = 1.0f;
        float releaseRate = 0.0f;
        float releaseSamples = 0.0f;
    };

    struct FilterState
    {
        float first = 0.0f;
        float second = 0.0f;
    };

    struct Voice
    {
        const SampleRegion* region = nullptr;
        int key = 60;
        int channel = 1;
        bool held = false;
        bool pedalled = false;
        bool loops = false;
        bool filters = false;
        juce::uint32 note = 0;
        float velocity = 0.0f;
        float bend = 0.0f;
        float pan = 0.0f;
        double position = 0.0;
        double increment = 1.0;
        double elapsed = 0.0;
        int tickLeft = 0;
        Envelope volume;
        Envelope modulation;
        std::array<float, 2> gains{};
        std::array<float, 2> gainSteps{};
        std::array<FilterState, 2> filterStates{};
        float filterGain = 1.0f;
        float filterA1 = 1.0f;
        float filterA2 = 0.0f;
        float filterA3 = 0.0f;
    };

    float parameterValue (size_t index) const noexcept;
    Settings readSettings() const noexcept;
    void publish (std::shared_ptr<const SampleProgram> newProgram);
    void handleMidi (const juce::MidiMessage& message, const SampleProgram& sounds, const Settings& settings) noexcept;
    void handleController (const juce::MidiMessage& message, const Settings& settings) noexcept;
    void startNote (int key, int channel, int velocity, const SampleProgram& sounds, const Settings& settings) noexcept;
    Voice& findFreeVoice() noexcept;
    void skipAhead (Voice& voice, double samples) const noexcept;
    void releaseVoice (Voice& voice, const Settings& settings, bool stops = false) const noexcept;
    std::array<float, 2> getGains (const Voice& voice, const Settings& settings) const noexcept;
    void updateVoice (Voice& voice, const Settings& settings) const noexcept;
    void updateFilter (Voice& voice, float frequency) const noexcept;
    bool renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start, int numSamples) const noexcept;
    void setReverb (float amount) noexcept;
    void addReverb (juce::AudioBuffer<float>& buffer, float amount) noexcept;

    int bank = 0;
    int program = 0;
    juce::String presetName;
    std::optional<KeySounds> keySounds;
    std::vector<std::shared_ptr<const SampleProgram>> programs;
    std::atomic<const SampleProgram*> published{nullptr};
    std::atomic<const SampleProgram*> inUse{nullptr};
    std::array<ParamRef, kNumParameters> parameters{};
    std::array<Voice, kNumVoices> voices{};
    std::array<float, kNumChannels> channelBend{};
    std::array<float, kNumChannels> channelPan{};
    std::array<float, kNumChannels> channelWheel{};
    std::array<bool, kNumChannels> channelPedal{};
    std::array<int, 3> elapsedParts{};
    int continuedKey = -1;
    juce::uint32 noteCounter = 0;
    juce::Reverb reverb;
    float reverbAmount = -1.0f;
    int quietSamples = 0;
    double sampleRate = 48000.0;
};
} // namespace syntra
