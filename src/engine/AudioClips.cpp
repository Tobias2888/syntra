#include "engine/AudioClips.h"

#include <cmath>

namespace syntra
{
namespace
{
    constexpr double kFadeSeconds = 0.003;

    float interpolate (const float* data, int numSamples, double position) noexcept
    {
        const int index = (int) std::floor (position);
        const float x = (float) (position - index);
        const auto at = [data, numSamples] (int i) noexcept { return i >= 0 && i < numSamples ? data[i] : 0.0f; };
        const float before = at (index - 1), current = at (index), next = at (index + 1), after = at (index + 2);
        const float c1 = 0.5f * (next - before);
        const float c2 = before - 2.5f * current + 2.0f * next - 0.5f * after;
        const float c3 = 0.5f * (after - before) + 1.5f * (current - next);
        return ((c3 * x + c2) * x + c1) * x + current;
    }
} // namespace

SongTime SongTime::create (double bpm, const AutomationLane* tempo, juce::int64 length)
{
    SongTime time;
    time.secondsPerTick = 60.0 / (bpm * kPpq);
    if (tempo == nullptr)
        return time;

    const auto secondsPerTickAt = [&] (double tick)
    {
        float value = 0.0f;
        const double current = tempo->valueAt (tick, value) ? automationToBpm (value) : bpm;
        return 60.0 / (current * kPpq);
    };

    double seconds = 0.0;
    const juce::int64 steps = length / kTableStep + 2;
    time.table.reserve ((size_t) steps);
    for (juce::int64 i = 0; i < steps; ++i)
    {
        time.table.push_back (seconds);
        seconds += secondsPerTickAt (((double) i + 0.5) * kTableStep) * kTableStep;
    }
    time.secondsPerTick = secondsPerTickAt ((double) (steps - 1) * kTableStep);
    return time;
}

double SongTime::secondsAt (double tick) const noexcept
{
    if (table.empty())
        return tick * secondsPerTick;

    const double position = tick / kTableStep;
    const size_t index = (size_t) juce::jmax (0.0, position);
    if (index + 1 >= table.size())
        return table.back() + (tick - (double) (table.size() - 1) * kTableStep) * secondsPerTick;

    return table[index] + (table[index + 1] - table[index]) * (position - (double) index);
}

void AudioClipRender::addTo (juce::AudioBuffer<float>& target, const SongTime& time, double sampleRate, double startTick,
                             double ticksPerSample, int targetStart, int numSamples, bool jumped) noexcept
{
    const double endTick = startTick + ticksPerSample * numSamples;
    if (source == nullptr || endTick <= (double) start || startTick >= (double) end)
        return;

    const int first = juce::jlimit (0, numSamples, (int) std::ceil (((double) start - startTick) / ticksPerSample));
    const int last = juce::jlimit (first, numSamples, (int) std::ceil (((double) end - startTick) / ticksPerSample));
    const double from = (time.secondsAt (startTick) - startSeconds + offsetSeconds) * sampleRate * rate;
    const double to = (time.secondsAt (endTick) - startSeconds + offsetSeconds) * sampleRate * rate;
    const double step = (to - from) / numSamples;
    const bool isExact = std::abs (step - 1.0) < 1.0e-6;
    const int firstExact = (int) std::floor (from + 0.5001);

    const float fromGain = ramp < 0.0f ? gain : ramp;
    const float gainStep = (gain - fromGain) / (float) numSamples;
    const float fadeSamples = (float) (kFadeSeconds * sampleRate);
    const float samplesToEnd = (float) (((double) end - startTick) / ticksPerSample);
    const float samplesFromStart = (float) ((startTick - (double) start) / ticksPerSample);
    const float fadeInSamples = (float) ((double) fadeIn / ticksPerSample);
    const float fadeOutSamples = (float) ((double) fadeOut / ticksPerSample);
    const int available = source->getNumSamples();
    const float* left = source->getReadPointer (0);
    const float* right = source->getReadPointer (1);
    float* outLeft = target.getWritePointer (0, targetStart);
    float* outRight = target.getWritePointer (1, targetStart);
    for (int i = first; i < last; ++i)
    {
        float level = fromGain + gainStep * (float) i;
        level *= juce::jlimit (0.0f, 1.0f, (samplesToEnd - (float) i) / fadeSamples);
        if (fadeInSamples > 1.0f)
        {
            level *= juce::jlimit (0.0f, 1.0f, (samplesFromStart + (float) i) / fadeInSamples);
        }
        if (fadeOutSamples > 1.0f)
        {
            level *= juce::jlimit (0.0f, 1.0f, (samplesToEnd - (float) i) / fadeOutSamples);
        }
        if (offsetSeconds > 0.0)
        {
            level *= juce::jlimit (0.0f, 1.0f, (samplesFromStart + (float) i) / fadeSamples);
        }
        if (jumped && (startTick > (double) start))
        {
            level *= juce::jmin (1.0f, (float) (i - first) / juce::jmin (fadeSamples, (float) (last - first)));
        }

        if (isExact)
        {
            const int index = firstExact + i;
            if (index >= 0 && index < available)
            {
                outLeft[i] += left[index] * level;
                outRight[i] += right[index] * level;
            }
            continue;
        }

        const double position = from + step * i;
        if (position >= 0.0 && position < available)
        {
            outLeft[i] += interpolate (left, available, position) * level;
            outRight[i] += interpolate (right, available, position) * level;
        }
    }
    ramp = gain;
}

std::vector<AudioClipRender> compileAudioClips (const Project& project, const std::map<int, int>& insertPositions, const SongTime& time,
                                                AudioSources& sources, double sampleRate, bool waitUntilReady)
{
    std::map<int, bool> mutedTracks;
    for (const Track& track : project.getTracks())
    {
        mutedTracks[track.getIndex()] = track.isMuted();
    }

    std::vector<AudioClipRender> result;
    for (const Clip& clip : project.getClips())
    {
        const AudioFile file = clip.getKind() == "audio" ? project.findAudioFile (clip.getRefId()) : AudioFile();
        if (!file.isValid() || clip.isMuted() || mutedTracks[clip.getTrack()])
            continue;

        const juce::String mode = clip.getStretchMode();
        AudioSources::Request request;
        request.file = juce::File (file.getPath());
        request.sampleRate = sampleRate;
        request.owner = clip.getId();

        AudioClipRender render;
        render.rate = mode == "resample" ? clip.getSpeed() : 1.0;
        if (mode == "stretch" || mode == "transient" || mode == "speech")
        {
            AudioSources::Request stretched = request;
            stretched.speed = clip.getSpeed();
            stretched.pitch = clip.getPitchSemis();
            stretched.algorithm = mode;
            render.source = sources.get (stretched, waitUntilReady);
            render.rate = render.source != nullptr ? 1.0 : clip.getSpeed();
        }
        if (render.source == nullptr)
        {
            render.source = sources.get (request, waitUntilReady);
        }
        if (render.source == nullptr)
            continue;

        render.idHash = clip.getId().hashCode64();
        render.start = clip.getStart();
        render.end = clip.getStart() + clip.getLength();
        render.fadeIn = juce::jmin (clip.getFadeIn(), clip.getLength());
        render.fadeOut = juce::jmin (clip.getFadeOut(), clip.getLength());
        render.startSeconds = time.secondsAt ((double) render.start);
        render.offsetSeconds = (double) clip.getOffset() * 60.0 / (project.getBpm() * kPpq);
        render.gain = juce::Decibels::decibelsToGain (clip.getGainDb());
        const std::map<int, int>::const_iterator insert = insertPositions.find (clip.getMixerInsert());
        render.insertPos = insert != insertPositions.end() ? insert->second : 0;
        result.push_back (std::move (render));
    }

    return result;
}
} // namespace syntra
