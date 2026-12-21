#pragma once

#include "ui/PrimaryButton.h"

#include <functional>

namespace syntra
{
class CrashQuestion final : public juce::Component
{
public:
    struct Answer
    {
        bool sends = false;
        bool alwaysSends = false;
        bool asksAgain = true;
    };

    explicit CrashQuestion (std::function<void (const Answer&)> onAnswer);

    static std::unique_ptr<juce::DialogWindow> createWindow (juce::Component& centre, std::function<void (const Answer&)> onAnswer);
    static juce::DialogWindow* launch (juce::Component& centre, std::function<void (const Answer&)> onAnswer);

    void answer (bool sends);
    juce::Button& getAlwaysBox() { return alwaysBox; }
    juce::Button& getNeverBox() { return neverBox; }
    juce::Button& getRefuseButton() { return refuseButton; }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void refresh();

    std::function<void (const Answer&)> onAnswer;
    juce::ToggleButton alwaysBox;
    juce::ToggleButton neverBox;
    juce::TextButton refuseButton;
    PrimaryButton sendButton;
};
} // namespace syntra
