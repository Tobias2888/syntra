#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class AboutView final : public juce::Component
{
public:
    AboutView();

    static juce::DialogWindow* launch (juce::Component& centre);
    static juce::String getSystemText();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    juce::TextButton githubButton;
    juce::TextButton reportButton;
    juce::TextButton closeButton;
};
} // namespace syntra
