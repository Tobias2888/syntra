#pragma once

#include "model/Model.h"
#include "ui/Metronome.h"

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
    bool isCountingIn() const { return countingIn; }

    void toggleMetronome();
    bool isMetronomeOn() const { return metronome.isEnabled(); }

    void update();

private:
    void timerCallback() override;
    void finishCountIn();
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
};
} // namespace syntra
