#include "fx/Effects.h"

namespace syntra::fx
{
namespace
{
    const juce::StringArray kEqTypes{"Off", "Peak", "Low Shelf", "High Shelf", "Low Cut", "High Cut"};
    const float kDefaultFreqs[ParametricEq::kNumBands] = {40.0f, 120.0f, 350.0f, 900.0f, 2200.0f, 5000.0f, 9000.0f, 15000.0f};

    Layout eqLayout()
    {
        Layout l;
        for (int b = 1; b <= ParametricEq::kNumBands; ++b)
        {
            const auto prefix = "b" + juce::String (b) + "_";
            const auto name = "Band " + juce::String (b) + " ";
            l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID{prefix + "type", 1}, name + "Type", kEqTypes, 0));
            juce::NormalisableRange<float> freq (20.0f, 20000.0f);
            freq.setSkewForCentre (1000.0f);
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{prefix + "freq", 1}, name + "Frequency", freq,
                                                                kDefaultFreqs[b - 1],
                                                                juce::AudioParameterFloatAttributes().withLabel ("Hz")));
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{prefix + "gain", 1}, name + "Gain",
                                                                juce::NormalisableRange<float> (-24.0f, 24.0f), 0.0f,
                                                                juce::AudioParameterFloatAttributes().withLabel ("dB")));
            juce::NormalisableRange<float> q (0.1f, 18.0f);
            q.setSkewForCentre (1.0f);
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{prefix + "q", 1}, name + "Q", q, 0.71f));
        }
        l.add (floatParam ("output", "Output", -24.0f, 24.0f, 0.0f, "dB"));
        return l;
    }

    Biquad::Type toBiquadType (int t)
    {
        switch (t)
        {
        case 2:
            return Biquad::Type::LowShelf;
        case 3:
            return Biquad::Type::HighShelf;
        case 4:
            return Biquad::Type::LowCut;
        case 5:
            return Biquad::Type::HighCut;
        default:
            return Biquad::Type::Peak;
        }
    }
} // namespace

ParametricEq::ParametricEq() : FxBase (kTypeId, eqLayout())
{
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto prefix = "b" + juce::String (b + 1) + "_";
        bands[(size_t) b].type = apvts.getRawParameterValue (prefix + "type");
        bands[(size_t) b].freq = apvts.getRawParameterValue (prefix + "freq");
        bands[(size_t) b].gain = apvts.getRawParameterValue (prefix + "gain");
        bands[(size_t) b].q = apvts.getRawParameterValue (prefix + "q");
    }
    output = param ("output");
}

void ParametricEq::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    for (auto& b : bands)
    {
        b.lastType = -1.0f;
        b.filter.reset();
    }
    updateBands();
}

void ParametricEq::updateBands() noexcept
{
    for (auto& b : bands)
    {
        const float t = b.type->load(), f = b.freq->load(), g = b.gain->load(), q = b.q->load();
        if (t == b.lastType && f == b.lastFreq && g == b.lastGain && q == b.lastQ)
            continue;
        b.lastType = t, b.lastFreq = f, b.lastGain = g, b.lastQ = q;
        b.active = juce::roundToInt (t) != 0;
        if (b.active)
            b.filter.set (toBiquadType (juce::roundToInt (t)), sampleRate, f, q, g);
    }
}

void ParametricEq::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    updateBands();
    const float gain = juce::Decibels::decibelsToGain (output->load());
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        auto* x = buffer.getWritePointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float v = x[i];
            for (auto& b : bands)
                if (b.active)
                    v = b.filter.process (v, ch);
            x[i] = v * gain;
        }
    }
}

double ParametricEq::responseDb (double freq) const noexcept
{
    double db = output->load();
    for (auto& b : bands)
        if (b.active)
            db += b.filter.magnitudeDb (freq, sampleRate);
    return db;
}

// ---- filter ---------------------------------------------------------------------------------------
FilterFx::FilterFx()
    : FxBase (kTypeId,
              []
              {
                  Layout l;
                  l.add (choiceParam ("mode", "Mode", {"Low Pass", "High Pass", "Band Pass"}, 0));
                  l.add (floatParam ("cutoff", "Cutoff", 20.0f, 20000.0f, 2000.0f, "Hz", 1000.0f));
                  l.add (floatParam ("resonance", "Resonance", 0.3f, 10.0f, 0.707f, "", 1.0f));
                  l.add (floatParam ("drive", "Drive", 0.0f, 24.0f, 0.0f, "dB"));
                  return l;
              }())
{
    mode = param ("mode");
    cutoff = param ("cutoff");
    resonance = param ("resonance");
    drive = param ("drive");
}

void FilterFx::prepareToPlay (double sr, int maxBlock)
{
    sampleRate = sr;
    svf.prepare ({sr, (juce::uint32) juce::jmax (1, maxBlock), 2});
    svf.reset();
}

void FilterFx::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int m = juce::roundToInt (mode->load());
    svf.setType (m == 1   ? juce::dsp::StateVariableTPTFilterType::highpass
                 : m == 2 ? juce::dsp::StateVariableTPTFilterType::bandpass
                          : juce::dsp::StateVariableTPTFilterType::lowpass);
    svf.setCutoffFrequency (juce::jlimit (20.0f, (float) (sampleRate * 0.45), cutoff->load()));
    svf.setResonance (resonance->load());
    const float driveGain = juce::Decibels::decibelsToGain (drive->load());
    const bool driven = drive->load() > 0.01f;

    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        auto* x = buffer.getWritePointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float v = driven ? std::tanh (x[i] * driveGain) : x[i];
            x[i] = svf.processSample (ch, v);
        }
    }
}
} // namespace syntra::fx
