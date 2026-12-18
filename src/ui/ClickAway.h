#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class ClickAway final : private juce::MouseListener
{
public:
    ClickAway();
    ~ClickAway() override;

    static bool endsTyping (const juce::Component& focused, const juce::Component& clicked, const juce::Component* modal);
    static juce::Component* findNextFocus (const juce::Component& editor, const juce::Component& clicked);

private:
    void mouseDown (const juce::MouseEvent& event) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClickAway)
};
} // namespace syntra
