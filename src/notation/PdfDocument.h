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
    int element = -1;
};

struct SheetElement
{
    juce::String id;
    juce::Rectangle<float> bounds;
    juce::Rectangle<float> head;
};

struct SheetStaff
{
    int measure = 0;
    int staff = 0;
    juce::Range<float> x;
    float contentLeft = 0.0f;
    std::vector<float> lines;

    float getTop() const { return lines.front(); }
    float getBottom() const { return lines.back(); }
    float getSpacing() const { return lines.size() > 1 ? (getBottom() - getTop()) / static_cast<float> (lines.size() - 1) : 1.0f; }
};

struct SheetPage
{
    juce::Point<float> size;
    std::vector<SheetShape> shapes;
    std::vector<SheetElement> elements;
    std::vector<SheetStaff> staves;

    void paint (juce::Graphics& g, const juce::AffineTransform& transform) const;
};

juce::MemoryBlock createPdf (const std::vector<SheetPage>& pages, const juce::String& title);
} // namespace syntra
