#include "fx/Effects.h"

namespace syntra::fx
{
FxBase::FxBase (const juce::String& id, Layout layout, const BusesProperties& buses)
    : BuiltinProcessor (id, ProcessorKind::Effect, buses, std::move (layout))
{
}

juce::AudioProcessor::BusesProperties FxBase::sidechainBuses()
{
    return BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
        .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true);
}

bool FxBase::sidechainLayoutOk (const BusesLayout& l)
{
    const auto out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    if (l.getMainInputChannelSet() != out)
        return false;
    return l.inputBuses.size() < 2 || l.inputBuses[1].isDisabled() || l.inputBuses[1].size() <= 2;
}

std::unique_ptr<juce::AudioParameterFloat> floatParam (const char* id, const char* name, float min, float max, float def, const char* label,
                                                       float skewCentre)
{
    juce::NormalisableRange<float> range (min, max);
    if (skewCentre > min && skewCentre < max)
        range.setSkewForCentre (skewCentre);
    return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{id, 1}, name, range, def,
                                                        juce::AudioParameterFloatAttributes().withLabel (label));
}

std::unique_ptr<juce::AudioParameterChoice> choiceParam (const char* id, const char* name, juce::StringArray choices, int def)
{
    return std::make_unique<juce::AudioParameterChoice> (juce::ParameterID{id, 1}, name, choices, def);
}

std::unique_ptr<juce::AudioParameterBool> boolParam (const char* id, const char* name, bool def)
{
    return std::make_unique<juce::AudioParameterBool> (juce::ParameterID{id, 1}, name, def);
}

void Biquad::set (Type type, double fs, double freq, double q, double gainDb) noexcept
{
    freq = juce::jlimit (10.0, fs * 0.49, freq);
    q = juce::jmax (0.05, q);
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = juce::MathConstants<double>::twoPi * freq / fs;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double alpha = sw / (2.0 * q);
    double nb0 = 1, nb1 = 0, nb2 = 0, na0 = 1, na1 = 0, na2 = 0;

    switch (type)
    {
    case Type::Peak:
        nb0 = 1 + alpha * A, nb1 = -2 * cw, nb2 = 1 - alpha * A;
        na0 = 1 + alpha / A, na1 = -2 * cw, na2 = 1 - alpha / A;
        break;
    case Type::LowShelf:
    {
        const double s = 2 * std::sqrt (A) * alpha;
        nb0 = A * ((A + 1) - (A - 1) * cw + s), nb1 = 2 * A * ((A - 1) - (A + 1) * cw), nb2 = A * ((A + 1) - (A - 1) * cw - s);
        na0 = (A + 1) + (A - 1) * cw + s, na1 = -2 * ((A - 1) + (A + 1) * cw), na2 = (A + 1) + (A - 1) * cw - s;
        break;
    }
    case Type::HighShelf:
    {
        const double s = 2 * std::sqrt (A) * alpha;
        nb0 = A * ((A + 1) + (A - 1) * cw + s), nb1 = -2 * A * ((A - 1) + (A + 1) * cw), nb2 = A * ((A + 1) + (A - 1) * cw - s);
        na0 = (A + 1) - (A - 1) * cw + s, na1 = 2 * ((A - 1) - (A + 1) * cw), na2 = (A + 1) - (A - 1) * cw - s;
        break;
    }
    case Type::LowCut:
        nb0 = (1 + cw) / 2, nb1 = -(1 + cw), nb2 = (1 + cw) / 2;
        na0 = 1 + alpha, na1 = -2 * cw, na2 = 1 - alpha;
        break;
    case Type::HighCut:
        nb0 = (1 - cw) / 2, nb1 = 1 - cw, nb2 = (1 - cw) / 2;
        na0 = 1 + alpha, na1 = -2 * cw, na2 = 1 - alpha;
        break;
    case Type::BandPass:
        nb0 = alpha, nb1 = 0, nb2 = -alpha;
        na0 = 1 + alpha, na1 = -2 * cw, na2 = 1 - alpha;
        break;
    }

    b0 = nb0 / na0, b1 = nb1 / na0, b2 = nb2 / na0, a1 = na1 / na0, a2 = na2 / na0;
}

double Biquad::magnitudeDb (double freq, double fs) const noexcept
{
    const std::complex<double> z = std::polar (1.0, -juce::MathConstants<double>::twoPi * freq / fs);
    const auto h = (b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z);
    return 20.0 * std::log10 (juce::jmax (1.0e-12, std::abs (h)));
}
} // namespace syntra::fx
