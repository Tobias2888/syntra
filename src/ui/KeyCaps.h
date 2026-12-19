#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
constexpr float kKeyCapHeight = 24.0f;

float getKeyCapsWidth (const juce::String& keys);
void paintKeyCaps (juce::Graphics& g, juce::Point<float> leftCentre, const juce::String& keys, const juce::Component& colours);
} // namespace syntra
