#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
double findTempoInName (const juce::String& name);
double detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate, bool isWholeSound);
double detectTempo (const juce::File& file);
double foldTempo (double tempo, double target);
} // namespace syntra
