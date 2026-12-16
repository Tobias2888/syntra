#pragma once

#include "model/Model.h"
#include "ui/Metronome.h"

#include <optional>
#include <vector>

namespace syntra
{
struct RecordingOptions
{
    bool metronome = true;
    bool playsOtherChannels = true;
    bool startsPlaying = false;
    bool replacesNotes = false;
    int countInBars = 1;
    int quantizeTicks = 0;
};

class Recording final : private juce::Timer
{
public:
    Recording (Project& project, EngineFacade& engine);
    ~Recording() override;

    void setOptions (const RecordingOptions& newOptions);
    const RecordingOptions& getOptions() const { return options; }

    void setArmed (bool shouldRecord);
    bool isArmed() const { return armed; }

    void start();
    void cancel();
    void finishCountIn();
    bool isCountingIn() const { return countingIn; }

    void toggleMetronome();
    bool isMetronomeOn() const { return metronome.isEnabled(); }

    void update();

    void notePlayed (const juce::String& channelId, int key, float velocity, bool isDown);
    void keyboardNote (const juce::String& channelId, int key, float velocity, bool isDown, juce::uint32 time);

private:
    struct PlayedNote
    {
        juce::String channelId;
        int key = 0;
        float velocity = 0.0f;
        juce::int64 start = 0;
        juce::uint32 pressedAt = 0;
        std::optional<juce::uint32> releasedAt;
        bool early = false;
    };

    struct Growth
    {
        juce::String patternId;
        juce::int64 original = 0;
        juce::int64 grown = 0;
    };

    void pressNote (const juce::String& channelId, int key, float velocity, juce::uint32 time, bool early);
    void releaseNote (const juce::String& channelId, int key, juce::uint32 time);
    void writeNote (const PlayedNote& note);
    void writeEarlyNotes();
    void finishTake();
    void resetTake();
    void growPattern (const TransportState& transport);
    void trimPattern();
    bool isCloseToStart (const PlayedNote& note) const;

    void timerCallback() override;
    void applyOptions();
    void updateMetronome();
    void silenceOthers();
    void restoreOthers();

    Project& project;
    EngineFacade& engine;
    Metronome metronome;
    RecordingOptions options;
    juce::String silencedFor;
    bool armed = false;
    bool countingIn = false;
    bool starting = false;
    bool active = false;
    bool metronomeOn = false;
    bool metronomeSuppressed = false;
    juce::uint32 countInDeadline = 0;
    juce::uint32 startDeadline = 0;
    juce::uint32 startTime = 0;
    juce::int64 startTick = 0;
    std::vector<PlayedNote> playedNotes;
    juce::StringArray replacedChannels;
    bool hasWritten = false;
    std::optional<Growth> growth;
    std::optional<juce::uint32> trimAt;
};
} // namespace syntra
