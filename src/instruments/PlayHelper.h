#pragma once

#include "engine/BuiltinProcessor.h"

#include <array>

namespace syntra
{
class PlayHelper final : public BuiltinProcessor
{
public:
    static constexpr const char* kTypeId = "playhelper";

    PlayHelper();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) SYNTRA_NONBLOCKING override;

private:
    struct Event
    {
        juce::int64 time = 0;
        juce::uint32 order = 0;
        juce::uint8 channel = 0;
        juce::uint8 key = 0;
        juce::uint8 velocity = 0;
        bool isOn = false;
    };

    struct HeldNote
    {
        juce::uint8 channel = 0;
        juce::uint8 key = 0;
        juce::uint8 velocity = 0;
    };

    struct Transport
    {
        double beat = 0.0;
        double beatsPerSample = 0.0;
        bool playing = false;
    };

    static constexpr int kMaxEvents = 1024;
    static constexpr int kMaxHeld = 64;
    static constexpr int kNumChannels = 16;
    static constexpr int kNumKeys = 128;

    void readTransport() noexcept;
    void clearNotes() noexcept;
    void silence (int sample) noexcept;
    void handleNote (const juce::MidiMessageMetadata& message, juce::int64 time) noexcept;
    void playChord (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept;
    void enterNote (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept;
    void holdNote (int channel, int key, int velocity, juce::int64 time) noexcept;
    void releaseHeldNote (int channel, int key) noexcept;
    void runSteps (juce::int64 until) noexcept;
    void playStep (juce::int64 time) noexcept;
    HeldNote pickNote (int step, int numNotes) noexcept;
    HeldNote getSortedNote (int index) const noexcept;
    double getStepBeats() const noexcept;
    double getBeat (juce::int64 time) const noexcept;
    juce::int64 getStepTime (juce::int64 step) const noexcept;
    juce::int64 getGrooveDelay (juce::int64 time) const noexcept;
    void playNote (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept;
    void schedule (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept;
    void sendDue (juce::int64 blockStart, juce::int64 blockEnd) noexcept;
    void send (const Event& event, int sample) noexcept;

    ParamRef chord;
    ParamRef strum;
    ParamRef pattern;
    ParamRef rate;
    ParamRef octaves;
    ParamRef gate;
    ParamRef groove;
    ParamRef grooveAmount;

    std::array<Event, kMaxEvents> events;
    int numEvents = 0;
    juce::uint32 nextOrder = 0;
    std::array<HeldNote, kMaxHeld> held;
    int numHeld = 0;
    std::array<std::array<juce::uint8, kNumKeys>, kNumChannels> sounding{};
    std::array<std::array<juce::uint8, kNumKeys>, kNumChannels> chordOf{};
    std::array<std::array<juce::int32, kNumKeys>, kNumChannels> grooveDelays{};
    juce::MidiBuffer output;

    Transport transport;
    double sampleRate = 48000.0;
    juce::int64 clock = 0;
    juce::int64 blockStartTime = 0;
    double freeBeat = 0.0;
    juce::int64 lastStep = -1;
    bool startsNow = false;
    juce::int64 startTime = 0;
    int stepCount = 0;
    juce::uint32 random = 1;
    int lastPattern = 0;
};
} // namespace syntra
