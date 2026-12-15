#include "ui/EndlessDrag.h"

namespace syntra
{
namespace
{
    constexpr float kEdgeShare = 1.0f / 6.0f;
} // namespace

void EndlessDrag::start (juce::Point<float> position)
{
    last = position;
    speed = {};
    target.reset();
}

juce::Point<float> EndlessDrag::move (juce::Point<float> position, juce::Rectangle<float> screen,
                                      const std::function<void (juce::Point<float>)>& moveCursor)
{
    if (target.has_value() && position.getDistanceFrom (*target + speed) < position.getDistanceFrom (last + speed))
    {
        last = *target;
        target.reset();
    }

    const juce::Point<float> delta = position - last;
    speed = delta;
    last = position;

    const juce::Rectangle<float> safeArea = screen.reduced (screen.getWidth() * kEdgeShare, screen.getHeight() * kEdgeShare);
    if (!target.has_value() && !screen.isEmpty() && !safeArea.contains (position))
    {
        target = screen.getCentre();
        moveCursor (*target);
    }
    return delta;
}
} // namespace syntra
