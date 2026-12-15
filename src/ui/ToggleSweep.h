#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace syntra
{
class ToggleSweep final : public juce::MouseListener
{
public:
    enum class Direction
    {
        Horizontal,
        Vertical
    };

    ToggleSweep (juce::Component& area, Direction direction);
    ~ToggleSweep() override;

    static void add (juce::Button& button, const juce::String& group, std::function<bool()> isOn, std::function<void()> toggle);

    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

private:
    struct Toggle final : public juce::ReferenceCountedObject
    {
        juce::String group;
        std::function<bool()> isOn;
        std::function<void()> toggle;
    };

    static Toggle* findToggle (juce::Component* component);
    int getPosition (const juce::MouseEvent& event) const;
    void setAt (int position);

    juce::Component& area;
    Direction direction;
    juce::String group;
    juce::Point<int> start;
    int lastPosition = 0;
    bool state = false;
};
} // namespace syntra
