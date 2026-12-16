#pragma once

#include "ui/UiContext.h"

namespace syntra
{
class LoopBar
{
public:
    LoopBar (UiContext& context, PlayMode mode, const TimeGrid& grid);

    bool isOverEdge (const juce::MouseEvent& event, juce::Rectangle<int> ruler) const;
    bool startDrag (const juce::MouseEvent& event, juce::Rectangle<int> ruler);
    void drag (const juce::MouseEvent& event, juce::Rectangle<int> ruler);
    void endDrag (const juce::MouseEvent& event);
    bool toggleStartPoint (const juce::MouseEvent& event, juce::Rectangle<int> ruler);

    juce::String getText() const;
    void paint (juce::Graphics& g, juce::Rectangle<int> ruler, juce::Rectangle<int> content, const juce::Component& colours) const;

    static juce::String getHint();

private:
    enum class Edge
    {
        None,
        Start,
        End
    };

    void paintStartPoint (juce::Graphics& g, juce::Rectangle<int> ruler, juce::Rectangle<int> content,
                          const juce::Component& colours) const;
    Edge findEdge (float x, juce::Rectangle<int> ruler) const;

    UiContext& context;
    PlayMode mode;
    const TimeGrid& grid;
    Edge edge = Edge::None;
    juce::int64 anchor = 0;
    juce::Range<juce::int64> original;
};
} // namespace syntra
