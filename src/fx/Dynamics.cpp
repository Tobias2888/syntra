#include "fx/Effects.h"

namespace syntra::fx
{
namespace
{
    /** One-pole smoothing coefficient for a time constant in ms. */
    float coefficient (double sampleRate, float ms)
    {
        return (float) std::exp (-1.0 / (juce::jmax (0.01, (double) ms) * 0.001 * sampleRate));
    }

    /** Level in dB of the detection signal at sample i: main input or (if enabled and present) the sidechain. */
    float detectDb (const juce::AudioBuffer<float>& b, int i, bool sidechain)
    {
        const int first = sidechain && b.getNumChannels() >= 4 ? 2 : 0;
        float peak = std::abs (b.getSample (first, i));
        if (b.getNumChannels() > first + 1)
            peak = juce::jmax (peak, std::abs (b.getSample (first + 1, i)));
        return juce::Decibels::gainToDecibels (peak, -120.0f);
    }
} // namespace

// ---- compressor -----------------------------------------------------------------------------------
CompressorFx::CompressorFx()
    : FxBase (
          kTypeId,
          []
          {
              Layout l;
              l.add (floatParam ("threshold", "Threshold", -60.0f, 0.0f, -18.0f, "dB"));
              l.add (floatParam ("ratio", "Ratio", 1.0f, 20.0f, 4.0f, ":1", 4.0f));
              l.add (floatParam ("attack", "Attack", 0.1f, 200.0f, 10.0f, "ms", 10.0f));
              l.add (floatParam ("release", "Release", 5.0f, 2000.0f, 120.0f, "ms", 150.0f));
              l.add (floatParam ("knee", "Knee", 0.0f, 24.0f, 6.0f, "dB"));
              l.add (floatParam ("makeup", "Makeup", 0.0f, 24.0f, 0.0f, "dB"));
              l.add (boolParam ("sidechain", "Sidechain", false));
              return l;
          }(),
          sidechainBuses())
{
    threshold = param ("threshold");
    ratio = param ("ratio");
    attack = param ("attack");
    release = param ("release");
    knee = param ("knee");
    makeup = param ("makeup");
    useSidechain = param ("sidechain");
}

bool CompressorFx::isBusesLayoutSupported (const BusesLayout& l) const { return sidechainLayoutOk (l); }

void CompressorFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    envelopeDb = -120.0f;
}

void CompressorFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const float t = threshold->load(), r = juce::jmax (1.0f, ratio->load()), k = knee->load(), mk = makeup->load();
    const float att = coefficient (sampleRate, attack->load()), rel = coefficient (sampleRate, release->load());
    const bool sc = useSidechain->load() > 0.5f;
    float maxReduction = 0.0f;

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float level = detectDb (buffer, i, sc);
        envelopeDb = level > envelopeDb ? att * envelopeDb + (1.0f - att) * level : rel * envelopeDb + (1.0f - rel) * level;

        // gain computer with soft knee
        const float over = envelopeDb - t;
        float reduction = 0.0f;
        if (2.0f * over > k)
            reduction = over * (1.0f - 1.0f / r);
        else if (k > 0.0f && 2.0f * over > -k)
            reduction = (1.0f - 1.0f / r) * (over + k / 2.0f) * (over + k / 2.0f) / (2.0f * k);
        maxReduction = juce::jmax (maxReduction, reduction);

        const float gain = juce::Decibels::decibelsToGain (mk - reduction);
        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
            buffer.setSample (ch, i, buffer.getSample (ch, i) * gain);
    }
    gainReductionDb.store (maxReduction);
}

// ---- limiter --------------------------------------------------------------------------------------
LimiterFx::LimiterFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (floatParam ("ceiling", "Ceiling", -24.0f, 0.0f, -0.3f, "dB"));
                  l.add (floatParam ("gain", "Input Gain", 0.0f, 24.0f, 0.0f, "dB"));
                  l.add (floatParam ("release", "Release", 1.0f, 1000.0f, 60.0f, "ms", 60.0f));
                  return l;
              }())
{
    ceiling = param ("ceiling");
    gain = param ("gain");
    release = param ("release");
}

void LimiterFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    envelope = 1.0f;
}

void LimiterFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const float ceil = juce::Decibels::decibelsToGain (ceiling->load());
    const float in = juce::Decibels::decibelsToGain (gain->load());
    const float rel = coefficient (sampleRate, release->load());
    const int channels = juce::jmin (2, buffer.getNumChannels());
    float minGain = 1.0f;

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        float peak = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            peak = juce::jmax (peak, std::abs (buffer.getSample (ch, i) * in));
        const float target = peak > ceil ? ceil / peak : 1.0f;
        envelope = target < envelope ? target : rel * envelope + (1.0f - rel) * target; // instant attack
        minGain = juce::jmin (minGain, envelope);
        for (int ch = 0; ch < channels; ++ch)
            buffer.setSample (ch, i, juce::jlimit (-ceil, ceil, buffer.getSample (ch, i) * in * envelope));
    }
    gainReductionDb.store (-juce::Decibels::gainToDecibels (minGain, -120.0f));
}

// ---- gate -----------------------------------------------------------------------------------------
GateFx::GateFx()
    : FxBase (
          kTypeId,
          []
          {
              Layout l;
              l.add (floatParam ("threshold", "Threshold", -80.0f, 0.0f, -40.0f, "dB"));
              l.add (floatParam ("range", "Range", -80.0f, 0.0f, -80.0f, "dB"));
              l.add (floatParam ("attack", "Attack", 0.1f, 50.0f, 1.0f, "ms", 5.0f));
              l.add (floatParam ("hold", "Hold", 0.0f, 500.0f, 50.0f, "ms", 50.0f));
              l.add (floatParam ("release", "Release", 5.0f, 2000.0f, 150.0f, "ms", 150.0f));
              l.add (boolParam ("sidechain", "Sidechain", false));
              return l;
          }(),
          sidechainBuses())
{
    threshold = param ("threshold");
    range = param ("range");
    attack = param ("attack");
    hold = param ("hold");
    release = param ("release");
    useSidechain = param ("sidechain");
}

bool GateFx::isBusesLayoutSupported (const BusesLayout& l) const { return sidechainLayoutOk (l); }

void GateFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    gateGain = 0.0f;
    envelope = 0.0f;
    holdCounter = 0;
}

void GateFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const float t = threshold->load();
    const float closed = juce::Decibels::decibelsToGain (range->load(), -80.0f);
    const float att = coefficient (sampleRate, attack->load()), rel = coefficient (sampleRate, release->load());
    const int holdSamples = (int) (hold->load() * 0.001 * sampleRate);
    const bool sc = useSidechain->load() > 0.5f;

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const bool open = detectDb (buffer, i, sc) > t;
        if (open)
            holdCounter = holdSamples;
        else if (holdCounter > 0)
            --holdCounter;
        const float target = open || holdCounter > 0 ? 1.0f : 0.0f;
        envelope = target > envelope ? att * envelope + (1.0f - att) * target : rel * envelope + (1.0f - rel) * target;
        gateGain = closed + (1.0f - closed) * envelope;
        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
            buffer.setSample (ch, i, buffer.getSample (ch, i) * gateGain);
    }
}
} // namespace syntra::fx
