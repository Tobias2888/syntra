#pragma once

#include "engine/AudioSources.h"
#include "engine/Sequence.h"

namespace syntra
{
struct SongTime
{
    static constexpr int kTableStep = 60;

    double secondsPerTick = 60.0 / (130.0 * kPpq);
    std::vector<double> table;

    static SongTime create (double bpm, const AutomationLane* tempo, juce::int64 length);
    double secondsAt (double tick) const noexcept;
};

struct AudioClipRender
{
    juce::int64 idHash = 0;
    juce::int64 start = 0;
    juce::int64 end = 0;
    juce::int64 fadeIn = 0;
    juce::int64 fadeOut = 0;
    double startSeconds = 0.0;
    double offsetSeconds = 0.0;
    double rate = 1.0;
    float gain = 1.0f;
    float ramp = -1.0f;
    int insertPos = 0;
    std::shared_ptr<const AudioSource> source;

    void addTo (juce::AudioBuffer<float>& target, const SongTime& time, double sampleRate, double startTick, double ticksPerSample,
                int targetStart, int numSamples, bool jumped) noexcept;
};

std::vector<AudioClipRender> compileAudioClips (const Project& project, const std::map<int, int>& insertPositions, const SongTime& time,
                                                AudioSources& sources, double sampleRate, bool waitUntilReady);
} // namespace syntra
