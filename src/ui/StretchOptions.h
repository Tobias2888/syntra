#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
struct StretchOptions
{
    juce::String sounds{"resample"};
    juce::String patterns{"resample"};
};

struct SoundInfo
{
    double seconds = 0.0;
    double tempo = 0.0;
    juce::Range<double> audible;
};
} // namespace syntra
