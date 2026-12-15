#include "ui/Metronome.h"

#include "model/Model.h"

namespace syntra
{
namespace
{
    constexpr double kAccentFrequency = 1760.0;
    constexpr double kBeatFrequency = 1174.7;
    constexpr double kDecaySeconds = 0.012;
    constexpr double kMaximumDrift = 2.0;
    constexpr float kClickLevel = 0.4f;
    constexpr float kSilence = 0.0001f;
    constexpr int kNoRequest = 0;
    constexpr int kCancelRequest = -1;
} // namespace

Metronome::Metronome (EngineFacade& e) : engine (e) {}

Metronome::~Metronome() { setEnabled (false); }

void Metronome::setEnabled (bool shouldTick)
{
    if (enabled == shouldTick)
        return;

    enabled = shouldTick;
    if (enabled)
    {
        engine.getDeviceManager().addAudioCallback (this);
    }
    else
    {
        engine.getDeviceManager().removeAudioCallback (this);
    }
}

void Metronome::setMetre (juce::int64 newBeatTicks, int newBeatsPerBar) noexcept
{
    beatTicks.store (juce::jmax (static_cast<juce::int64> (1), newBeatTicks));
    beatsPerBar.store (juce::jmax (1, newBeatsPerBar));
}

void Metronome::startCountIn (int beats) noexcept
{
    countInDone.store (false);
    countInRequest.store (juce::jmax (1, beats));
}

void Metronome::cancelCountIn() noexcept
{
    countInDone.store (false);
    countInRequest.store (kCancelRequest);
}

void Metronome::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate;
    position = 0.0;
    activeBeatTicks = 0;
    level = 0.0f;
    decay = static_cast<float> (std::exp (-1.0 / (kDecaySeconds * sampleRate)));
}

void Metronome::render (float* const* output, int numChannels, int numSamples, const TransportState& transport)
{
    const double ticksPerSample = transport.bpm / 60.0 * kPpq / sampleRate;
    const double blockTicks = ticksPerSample * numSamples;
    const double expectedEnd = static_cast<double> (transport.tick);
    const juce::int64 beat = beatTicks.load();
    const int request = countInRequest.exchange (kNoRequest);
    if (request != kNoRequest)
    {
        countInBeats = juce::jmax (0, request);
        position = 0.0;
        nextBeat = 0;
        activeBeatTicks = beat;
    }
    if (transport.playing)
    {
        countInBeats = 0;
    }

    const bool hasJumped = transport.playing && std::abs (position + blockTicks - expectedEnd) > kMaximumDrift;
    if (hasJumped)
    {
        position = expectedEnd - blockTicks;
    }
    if (hasJumped || beat != activeBeatTicks)
    {
        activeBeatTicks = beat;
        nextBeat = static_cast<juce::int64> (std::ceil (position / static_cast<double> (beat)));
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const bool isAllowed = countInBeats == 0 || nextBeat < countInBeats;
        if (isAllowed && position + ticksPerSample * i >= static_cast<double> (nextBeat * beat))
        {
            phase = 0.0;
            phaseStep =
                juce::MathConstants<double>::twoPi * (nextBeat % beatsPerBar.load() == 0 ? kAccentFrequency : kBeatFrequency) / sampleRate;
            level = kClickLevel;
            ++nextBeat;
        }
        if (level < kSilence)
            continue;

        const float value = static_cast<float> (std::sin (phase)) * level;
        phase += phaseStep;
        level *= decay;
        for (int channel = 0; channel < juce::jmin (2, numChannels); ++channel)
        {
            if (output[channel] != nullptr)
            {
                output[channel][i] += value;
            }
        }
    }
    position += blockTicks;
    if (countInBeats > 0 && position + blockTicks * 0.5 >= static_cast<double> (countInBeats * beat))
    {
        countInDone.store (true);
    }
}

void Metronome::audioDeviceAboutToStart (juce::AudioIODevice* device) { prepare (device->getCurrentSampleRate()); }

void Metronome::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* output, int numOutputs, int numSamples,
                                                  const juce::AudioIODeviceCallbackContext&)
{
    for (int channel = 0; channel < numOutputs; ++channel)
    {
        if (output[channel] != nullptr)
        {
            juce::FloatVectorOperations::clear (output[channel], numSamples);
        }
    }
    render (output, numOutputs, numSamples, engine.getTransportState());
}
} // namespace syntra
