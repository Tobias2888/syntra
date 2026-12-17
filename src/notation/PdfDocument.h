#pragma once

#include <juce_graphics/juce_graphics.h>

#include <vector>

namespace syntra
{
struct SheetShape
{
    juce::Path path;
    float strokeWidth = 0.0f;
    bool hasRoundEnds = false;
};

struct SheetPage
{
    juce::Point<float> size;
    std::vector<SheetShape> shapes;

    void paint (juce::Graphics& g, const juce::AffineTransform& transform) const;
};

juce::MemoryBlock createPdf (const std::vector<SheetPage>& pages, const juce::String& title);
} // namespace syntra
