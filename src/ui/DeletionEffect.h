#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace syntra
{
class DeletionEffect final : private juce::Timer
{
public:
    explicit DeletionEffect (juce::Component& target);

    void add (std::function<juce::Rectangle<float>()> getBounds);
    void paint (juce::Graphics& g) const;
    bool isActive() const { return !ghosts.empty(); }

private:
    struct Ghost
    {
        std::function<juce::Rectangle<float>()> getBounds;
        juce::uint32 startTime;
    };

    void timerCallback() override;

    juce::Component& target;
    std::vector<Ghost> ghosts;
};
} // namespace syntra
