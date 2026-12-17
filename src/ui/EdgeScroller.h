#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <utility>

namespace syntra
{
class EdgeScroller
{
public:
    static constexpr int kRepeatMs = 20;

    juce::Point<float> getStep (juce::Rectangle<float> area, juce::Point<float> pressed, juce::Point<float> position)
    {
        const juce::Rectangle<float> inner = area.reduced (juce::jmin (kEdge, area.getWidth() / 4.0f), juce::jmin (kEdge, area.getHeight() / 4.0f));
        const juce::Point<float> start = area.getConstrainedPoint (pressed);
        const float left = juce::jmin (inner.getX(), start.x);
        const float right = juce::jmax (inner.getRight(), start.x);
        const float top = juce::jmin (inner.getY(), start.y);
        const float bottom = juce::jmax (inner.getBottom(), start.y);
        const juce::Point<float> distance (position.x - juce::jlimit (left, right, position.x),
                                           position.y - juce::jlimit (top, bottom, position.y));
        if (distance.isOrigin())
            return {};

        const juce::uint32 now = juce::Time::getMillisecondCounter();
        const float elapsed = static_cast<float> (juce::jmin (kLongestStepMs, now - std::exchange (lastStep, now)));
        return {getSpeed (distance.x) * elapsed, getSpeed (distance.y) * elapsed};
    }

private:
    static constexpr float kEdge = 12.0f;
    static constexpr float kSpeedPerPixel = 0.015f;
    static constexpr float kFastest = 1.5f;
    static constexpr juce::uint32 kLongestStepMs = 40;

    static float getSpeed (float distance) { return juce::jlimit (-kFastest, kFastest, distance * kSpeedPerPixel); }

    juce::uint32 lastStep = 0;
};
} // namespace syntra
