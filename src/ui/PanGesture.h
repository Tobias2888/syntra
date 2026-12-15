#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace syntra
{
class PanGesture final : public juce::MouseListener
{
public:
    PanGesture (juce::Component& target, std::function<void (juce::Point<float>)> onPan);
    ~PanGesture() override;

    std::function<juce::Rectangle<int>()> getArea;

    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;

private:
    juce::Component& target;
    std::function<void (juce::Point<float>)> onPan;
    juce::Component::SafePointer<juce::Component> grabbed;
    juce::MouseCursor previousCursor;
    juce::Point<float> last;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PanGesture)
};
} // namespace syntra
