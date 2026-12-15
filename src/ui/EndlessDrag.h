#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace syntra
{
class EndlessDrag
{
public:
    void start (juce::Point<float> position);
    juce::Point<float> move (juce::Point<float> position, juce::Rectangle<float> screen,
                             const std::function<void (juce::Point<float>)>& moveCursor);

private:
    juce::Point<float> last;
    juce::Point<float> speed;
    std::optional<juce::Point<float>> target;
};
} // namespace syntra
