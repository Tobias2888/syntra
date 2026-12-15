#pragma once

#include "model/Model.h"

namespace syntra
{
void drawPatternNotes (juce::Graphics& g, const Pattern& pattern, juce::Rectangle<float> area, double pixelsPerTick, juce::int64 offset,
                       juce::Colour colour);
} // namespace syntra
