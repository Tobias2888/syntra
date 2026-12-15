#include "fx/Effects.h"

namespace syntra::fx
{
namespace
{
    const juce::StringArray kDivisions{"1/32",        "1/16", "1/16 dotted", "1/8 triplet", "1/8",  "1/8 dotted",
                                       "1/4 triplet", "1/4",  "1/4 dotted",  "1/2",         "1 bar"};
    const double kDivisionBeats[] = {0.125, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0};
    constexpr double kMaxDelaySeconds = 4.0;

    float readInterpolated (const juce::AudioBuffer<float>& line, int channel, int writePos, float delaySamples) noexcept
    {
        const int size = line.getNumSamples();
        float readPos = (float) writePos - delaySamples;
        while (readPos < 0.0f)
            readPos += (float) size;
        const int i0 = (int) readPos % size;
        const int i1 = (i0 + 1) % size;
        const float frac = readPos - std::floor (readPos);
        const float* d = line.getReadPointer (channel);
        return d[i0] + frac * (d[i1] - d[i0]);
    }
} // namespace

// ---- delay ----------------------------------------------------------------------------------------
DelayFx::DelayFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (boolParam ("sync", "Tempo Sync", true));
                  l.add (choiceParam ("division", "Division", kDivisions, 5));
                  l.add (floatParam ("time", "Time", 1.0f, 2000.0f, 375.0f, "ms", 300.0f));
                  l.add (floatParam ("feedback", "Feedback", 0.0f, 0.95f, 0.4f));
                  l.add (floatParam ("wet", "Wet", 0.0f, 1.0f, 0.35f));
                  l.add (floatParam ("dry", "Dry", 0.0f, 1.0f, 1.0f));
                  l.add (boolParam ("pingpong", "Ping-Pong", false));
                  l.add (floatParam ("lowcut", "Low Cut", 20.0f, 2000.0f, 120.0f, "Hz", 200.0f));
                  l.add (floatParam ("highcut", "High Cut", 1000.0f, 20000.0f, 8000.0f, "Hz", 6000.0f));
                  return l;
              }())
{
    sync = param ("sync");
    division = param ("division");
    timeMs = param ("time");
    feedback = param ("feedback");
    wet = param ("wet");
    dry = param ("dry");
    pingPong = param ("pingpong");
    lowCut = param ("lowcut");
    highCut = param ("highcut");
}

void DelayFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    line.setSize (2, (int) (sr * kMaxDelaySeconds) + 4);
    line.clear();
    writePos = 0;
    smoothedDelay = -1.0f;
    tone.reset();
    lowCutState[0] = lowCutState[1] = 0.0f;
}

void DelayFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    double delaySeconds = timeMs->load() * 0.001;
    if (sync->load() > 0.5f)
    {
        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    bpm = *b;
        delaySeconds =
            kDivisionBeats[juce::jlimit (0, (int) std::size (kDivisionBeats) - 1, juce::roundToInt (division->load()))] * 60.0 / bpm;
    }
    const float target = (float) juce::jlimit (1.0, kMaxDelaySeconds * sampleRate, delaySeconds * sampleRate);
    if (smoothedDelay < 0.0f)
        smoothedDelay = target;

    // feedback path: band-limited (high cut in `tone`, low cut via a one-pole high-pass)
    tone.set (Biquad::Type::HighCut, sampleRate, highCut->load(), 0.707, 0.0);
    const float hpCoeff = (float) std::exp (-juce::MathConstants<double>::twoPi * lowCut->load() / sampleRate);

    const float fb = feedback->load(), w = wet->load(), d = dry->load();
    const bool pp = pingPong->load() > 0.5f;
    const int channels = juce::jmin (2, buffer.getNumChannels());
    const int size = line.getNumSamples();

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        smoothedDelay += (target - smoothedDelay) * 0.0005f; // glide when the time changes
        float in[2] = {buffer.getSample (0, i), buffer.getSample (channels > 1 ? 1 : 0, i)};
        float delayed[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            float v = readInterpolated (line, ch, writePos, smoothedDelay);
            v = tone.process (v, ch);
            lowCutState[ch] = hpCoeff * lowCutState[ch] + (1.0f - hpCoeff) * v;
            delayed[ch] = v - lowCutState[ch];
        }

        if (pp)
        {
            line.setSample (0, writePos, 0.5f * (in[0] + in[1]) + fb * delayed[1]);
            line.setSample (1, writePos, fb * delayed[0]);
        }
        else
        {
            line.setSample (0, writePos, in[0] + fb * delayed[0]);
            line.setSample (1, writePos, in[1] + fb * delayed[1]);
        }
        writePos = (writePos + 1) % size;

        for (int ch = 0; ch < channels; ++ch)
            buffer.setSample (ch, i, in[ch] * d + delayed[ch] * w);
    }
}

// ---- reverb ---------------------------------------------------------------------------------------
ReverbFx::ReverbFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (floatParam ("size", "Size", 0.0f, 1.0f, 0.6f));
                  l.add (floatParam ("damping", "Damping", 0.0f, 1.0f, 0.5f));
                  l.add (floatParam ("width", "Width", 0.0f, 1.0f, 1.0f));
                  l.add (floatParam ("wet", "Wet", 0.0f, 1.0f, 0.3f));
                  l.add (floatParam ("dry", "Dry", 0.0f, 1.0f, 1.0f));
                  l.add (boolParam ("freeze", "Freeze", false));
                  l.add (floatParam ("predelay", "Pre-Delay", 0.0f, 250.0f, 10.0f, "ms", 40.0f));
                  return l;
              }())
{
    size = param ("size");
    damping = param ("damping");
    width = param ("width");
    wet = param ("wet");
    dry = param ("dry");
    freeze = param ("freeze");
    preDelayMs = param ("predelay");
}

void ReverbFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    reverb.setSampleRate (sr);
    reverb.reset();
    preDelay.setSize (2, (int) (sr * 0.25) + 2);
    preDelay.clear();
    preDelayPos = 0;
}

void ReverbFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    juce::Reverb::Parameters p;
    p.roomSize = size->load();
    p.damping = damping->load();
    p.width = width->load();
    p.wetLevel = 1.0f; // wet/dry mixed here so the pre-delay only affects the wet signal
    p.dryLevel = 0.0f;
    p.freezeMode = freeze->load() > 0.5f ? 1.0f : 0.0f;
    reverb.setParameters (p);

    const float w = wet->load(), d = dry->load();
    const int delay = juce::jlimit (0, preDelay.getNumSamples() - 1, (int) (preDelayMs->load() * 0.001 * sampleRate));
    const int channels = juce::jmin (2, buffer.getNumChannels());
    const int lineSize = preDelay.getNumSamples();

    // one sample at a time keeps the output independent of the block size
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        float l = buffer.getSample (0, i), r = buffer.getSample (channels > 1 ? 1 : 0, i);
        preDelay.setSample (0, preDelayPos, l);
        preDelay.setSample (1, preDelayPos, r);
        const int readPos = (preDelayPos - delay + lineSize) % lineSize;
        float wl = preDelay.getSample (0, readPos), wr = preDelay.getSample (1, readPos);
        preDelayPos = (preDelayPos + 1) % lineSize;
        reverb.processStereo (&wl, &wr, 1);
        buffer.setSample (0, i, l * d + wl * w);
        if (channels > 1)
            buffer.setSample (1, i, r * d + wr * w);
    }
}
} // namespace syntra::fx
