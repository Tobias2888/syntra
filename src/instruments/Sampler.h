#pragma once

#include "engine/BuiltinProcessor.h"

#include <array>
#include <atomic>

namespace syntra
{
class Sampler final : public BuiltinProcessor
{
public:
    static inline const juce::String kTypeId{"sampler"};

    Sampler();

    bool loadFile (const juce::File& file);
    const juce::File& getFile() const noexcept { return sampleFile; }

    static juce::String createState (const juce::File& file, bool oneShot = true);

    void prepareToPlay (double newSampleRate, int maxBlockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) SYNTRA_NONBLOCKING override;
    using BuiltinProcessor::processBlock;
    bool canStartInsideNote() const noexcept override { return true; }

protected:
    void saveExtraState (juce::ValueTree& extra) override;
    void loadExtraState (const juce::ValueTree& extra) override;

private:
    static constexpr int kNumVoices = 16;
    static constexpr int kNumChannels = 17;

    struct Sample
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
    };

    enum class Stage
    {
        Off,
        Attack,
        Decay,
        Sustain,
        Release
    };

    struct Voice
    {
        Stage stage = Stage::Off;
        int key = 0;
        int channel = 1;
        bool held = false;
        double bend = 1.0;
        float pan = 0.0f;
        double position = 0.0;
        double increment = 1.0;
        float velocity = 0.0f;
        float level = 0.0f;
        float releaseStep = 0.0f;
        float fade = 1.0f;
        float fadeStep = 0.0f;
        juce::uint32 age = 0;
    };

    struct Settings
    {
        float gain;
        float attackStep;
        float decayStep;
        float sustain;
        float releaseSamples;
        double start;
        double end;
        bool oneShot;
        bool loop;
        bool reverse;
    };

    void publish (std::unique_ptr<const Sample> sample);
    float parameterValue (size_t index) const noexcept;
    Settings readSettings (const Sample& sample) const noexcept;
    void handleMidi (const juce::MidiMessage& message, const Sample& sample, const Settings& settings) noexcept;
    void handleExpression (const juce::MidiMessage& message) noexcept;
    void startVoice (int key, int channel, float velocity, const Sample& sample, const Settings& settings) noexcept;
    double takeSpeed() noexcept;
    double getIncrement (int key, const Sample& sample, const Settings& settings) const noexcept;
    void continueVoice (int key, int channel, const Sample& sample, const Settings& settings) noexcept;
    void skipAhead (Voice& voice, double seconds, const Settings& settings) const noexcept;
    void releaseVoice (Voice& voice, float samples) const noexcept;
    void renderVoice (Voice& voice, const Sample& sample, const Settings& settings, juce::AudioBuffer<float>& buffer, int start,
                      int numSamples) noexcept;
    float advanceEnvelope (Voice& voice, const Settings& settings) const noexcept;

    juce::File sampleFile;
    std::vector<std::unique_ptr<const Sample>> samples;
    std::atomic<const Sample*> published{nullptr};
    std::atomic<const Sample*> inUse{nullptr};
    std::array<std::atomic<float>*, 11> parameters{};
    std::array<Voice, kNumVoices> voices{};
    std::array<double, kNumChannels> channelBend{};
    std::array<float, kNumChannels> channelPan{};
    std::array<int, 3> elapsedParts{};
    std::array<int, 3> speedParts{};
    int continuedKey = -1;
    double sampleRate = 48000.0;
    juce::uint32 voiceCounter = 0;
};
} // namespace syntra
