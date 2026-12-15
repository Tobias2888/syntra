#include "fx/Effects.h"

#include "engine/ProcessorRegistry.h"

namespace syntra::fx
{
// ---- distortion -----------------------------------------------------------------------------------
DistortionFx::DistortionFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (choiceParam ("mode", "Mode", {"Soft", "Hard", "Foldback", "Asymmetric"}, 0));
                  l.add (floatParam ("drive", "Drive", 0.0f, 48.0f, 12.0f, "dB"));
                  l.add (floatParam ("tone", "Tone", 500.0f, 20000.0f, 12000.0f, "Hz", 4000.0f));
                  l.add (floatParam ("output", "Output", -24.0f, 12.0f, -6.0f, "dB"));
                  return l;
              }())
{
    mode = param ("mode");
    drive = param ("drive");
    tone = param ("tone");
    output = param ("output");
}

void DistortionFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    toneFilter.reset();
    lastTone = -1.0f;
}

void DistortionFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (tone->load() != lastTone)
    {
        lastTone = tone->load();
        toneFilter.set (Biquad::Type::HighCut, sampleRate, lastTone, 0.707, 0.0);
    }
    const float g = juce::Decibels::decibelsToGain (drive->load());
    const float out = juce::Decibels::decibelsToGain (output->load());
    const int m = juce::roundToInt (mode->load());

    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        auto* x = buffer.getWritePointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float v = x[i] * g;
            switch (m)
            {
            case 1:
                v = juce::jlimit (-1.0f, 1.0f, v);
                break;
            case 2: // foldback
                while (std::abs (v) > 1.0f)
                    v = v > 0.0f ? 2.0f - v : -2.0f - v;
                break;
            case 3:
                v = v >= 0.0f ? std::tanh (v) : std::tanh (0.5f * v) * 0.9f;
                break;
            default:
                v = std::tanh (v);
                break;
            }
            x[i] = toneFilter.process (v, ch) * out;
        }
    }
}

// ---- chorus / flanger -----------------------------------------------------------------------------
ModDelayFx::ModDelayFx (const juce::String& id, bool isFlanger)
    : FxBase (id,
              [isFlanger]
              {
                  Layout l;
                  l.add (floatParam ("rate", "Rate", 0.01f, 10.0f, isFlanger ? 0.25f : 0.8f, "Hz", 1.0f));
                  l.add (floatParam ("depth", "Depth", 0.0f, 1.0f, isFlanger ? 0.7f : 0.5f));
                  l.add (floatParam ("delay", "Delay", isFlanger ? 0.5f : 5.0f, isFlanger ? 10.0f : 30.0f, isFlanger ? 2.0f : 15.0f, "ms"));
                  l.add (floatParam ("feedback", "Feedback", -0.95f, 0.95f, isFlanger ? 0.5f : 0.0f));
                  l.add (floatParam ("mix", "Mix", 0.0f, 1.0f, 0.5f));
                  return l;
              }())
    , flanger (isFlanger)
{
    rate = param ("rate");
    depth = param ("depth");
    delayMs = param ("delay");
    feedback = param ("feedback");
    mix = param ("mix");
}

void ModDelayFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    line.setSize (2, (int) (sr * 0.05) + 4);
    line.clear();
    writePos = 0;
    phase = 0.0;
    fbState[0] = fbState[1] = 0.0f;
}

void ModDelayFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const double inc = juce::MathConstants<double>::twoPi * rate->load() / sampleRate;
    const float base = delayMs->load() * 0.001f * (float) sampleRate;
    const float modRange = base * (flanger ? 0.95f : 0.6f) * depth->load();
    const float fb = feedback->load(), m = mix->load();
    const int channels = juce::jmin (2, buffer.getNumChannels());
    const int size = line.getNumSamples();

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const float in = buffer.getSample (juce::jmin (ch, channels - 1), i);
            const double lfo = std::sin (phase + (ch == 1 ? juce::MathConstants<double>::halfPi : 0.0));
            const float d = juce::jlimit (1.0f, (float) size - 2.0f, base + modRange * (float) lfo);
            float readPos = (float) writePos - d;
            if (readPos < 0.0f)
                readPos += (float) size;
            const int i0 = (int) readPos % size, i1 = (i0 + 1) % size;
            const float frac = readPos - std::floor (readPos);
            const float delayed = line.getSample (ch, i0) + frac * (line.getSample (ch, i1) - line.getSample (ch, i0));
            line.setSample (ch, writePos, in + fb * delayed);
            if (ch < channels)
                buffer.setSample (ch, i, in * (1.0f - m) + delayed * m);
        }
        writePos = (writePos + 1) % size;
        phase += inc;
        if (phase > juce::MathConstants<double>::twoPi)
            phase -= juce::MathConstants<double>::twoPi;
    }
}

// ---- phaser ---------------------------------------------------------------------------------------
PhaserFx::PhaserFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (floatParam ("rate", "Rate", 0.01f, 10.0f, 0.4f, "Hz", 1.0f));
                  l.add (floatParam ("depth", "Depth", 0.0f, 1.0f, 0.7f));
                  l.add (floatParam ("centre", "Centre", 100.0f, 5000.0f, 800.0f, "Hz", 800.0f));
                  l.add (floatParam ("feedback", "Feedback", -0.9f, 0.9f, 0.5f));
                  l.add (floatParam ("mix", "Mix", 0.0f, 1.0f, 0.5f));
                  return l;
              }())
{
    rate = param ("rate");
    depth = param ("depth");
    centre = param ("centre");
    feedback = param ("feedback");
    mix = param ("mix");
}

void PhaserFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    std::fill (&stageState[0][0], &stageState[0][0] + 2 * kStages, 0.0f);
    fb[0] = fb[1] = 0.0f;
    phase = 0.0;
}

void PhaserFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const double inc = juce::MathConstants<double>::twoPi * rate->load() / sampleRate;
    const float c = centre->load(), dp = depth->load(), f = feedback->load(), m = mix->load();
    const int channels = juce::jmin (2, buffer.getNumChannels());

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        for (int ch = 0; ch < channels; ++ch)
        {
            const double lfo = std::sin (phase + (ch == 1 ? juce::MathConstants<double>::halfPi : 0.0));
            const double freq = juce::jlimit (20.0, sampleRate * 0.45, c * std::pow (2.0, 2.0 * dp * lfo)); // +-2 octaves
            const double t = std::tan (juce::MathConstants<double>::pi * freq / sampleRate);
            const float a = (float) ((t - 1.0) / (t + 1.0));
            const float in = buffer.getSample (ch, i);
            float v = in + f * fb[ch];
            for (int s = 0; s < kStages; ++s)
            {
                const float y = a * v + stageState[ch][s];
                stageState[ch][s] = v - a * y;
                v = y;
            }
            fb[ch] = v;
            buffer.setSample (ch, i, in * (1.0f - m) + v * m);
        }
        phase += inc;
        if (phase > juce::MathConstants<double>::twoPi)
            phase -= juce::MathConstants<double>::twoPi;
    }
}

// ---- bitcrusher -----------------------------------------------------------------------------------
BitcrusherFx::BitcrusherFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (floatParam ("bits", "Bits", 1.0f, 16.0f, 8.0f));
                  l.add (floatParam ("downsample", "Downsample", 1.0f, 50.0f, 4.0f, "x", 8.0f));
                  l.add (floatParam ("mix", "Mix", 0.0f, 1.0f, 1.0f));
                  return l;
              }())
{
    bits = param ("bits");
    downsample = param ("downsample");
    mix = param ("mix");
}

void BitcrusherFx::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    held[0] = held[1] = 0.0f;
    counter = 0.0;
}

void BitcrusherFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const float levels = std::pow (2.0f, bits->load() - 1.0f);
    const double factor = juce::jmax (1.0f, downsample->load());
    const float m = mix->load();
    const int channels = juce::jmin (2, buffer.getNumChannels());

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const bool take = counter <= 0.0;
        if (take)
            counter += factor;
        counter -= 1.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float in = buffer.getSample (ch, i);
            if (take)
                held[ch] = std::round (in * levels) / levels;
            buffer.setSample (ch, i, in * (1.0f - m) + held[ch] * m);
        }
    }
}

// ---- registration ---------------------------------------------------------------------------------
void registerFxBuiltins()
{
    auto add = [] (const juce::String& id, const juce::String& name, const juce::String& category,
                   std::function<std::unique_ptr<juce::AudioProcessor>()> make)
    { registerBuiltin ({id, name, category, ProcessorKind::Effect, std::move (make)}); };

    add (ParametricEq::kTypeId, "Parametric EQ", "EQ & Filter", [] { return std::make_unique<ParametricEq>(); });
    add (FilterFx::kTypeId, "Filter", "EQ & Filter", [] { return std::make_unique<FilterFx>(); });
    add (CompressorFx::kTypeId, "Compressor", "Dynamics", [] { return std::make_unique<CompressorFx>(); });
    add (LimiterFx::kTypeId, "Limiter", "Dynamics", [] { return std::make_unique<LimiterFx>(); });
    add (GateFx::kTypeId, "Gate", "Dynamics", [] { return std::make_unique<GateFx>(); });
    add (DelayFx::kTypeId, "Delay", "Delay & Reverb", [] { return std::make_unique<DelayFx>(); });
    add (ReverbFx::kTypeId, "Reverb", "Delay & Reverb", [] { return std::make_unique<ReverbFx>(); });
    add (DistortionFx::kTypeId, "Distortion", "Distortion", [] { return std::make_unique<DistortionFx>(); });
    add ("chorus", "Chorus", "Modulation", [] { return std::make_unique<ModDelayFx> ("chorus", false); });
    add ("flanger", "Flanger", "Modulation", [] { return std::make_unique<ModDelayFx> ("flanger", true); });
    add (PhaserFx::kTypeId, "Phaser", "Modulation", [] { return std::make_unique<PhaserFx>(); });
    add (BitcrusherFx::kTypeId, "Bitcrusher", "Lo-fi", [] { return std::make_unique<BitcrusherFx>(); });
}
} // namespace syntra::fx
