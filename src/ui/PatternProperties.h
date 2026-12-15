#pragma once

#include "ui/UiContext.h"

namespace syntra
{
class PatternHeader final : public juce::Component
{
public:
    static constexpr int kHeight = 62;

    explicit PatternHeader (UiContext& context);

    std::function<void()> onClose;

    void setPattern (const Pattern& newPattern);
    juce::Label& getName() { return name; }
    juce::TextButton& getRackButton() { return rackButton; }
    juce::TextButton& getPianoButton() { return pianoButton; }

    void resized() override;

private:
    void open (PanelId panel);
    void showColours();

    UiContext& context;
    Pattern pattern;
    juce::Label name;
    juce::TextButton colourButton;
    juce::TextButton rackButton;
    juce::TextButton pianoButton;
};

class PatternProperties final : public ModelView
{
public:
    PatternProperties (UiContext& context, const Pattern& pattern);
    ~PatternProperties() override;

    std::function<void()> onClose;
    std::function<void()> onDelete;

    PatternHeader& getHeader() { return header; }
    juce::TextButton& getCloneButton() { return cloneButton; }

    void resized() override;

private:
    void modelChanged() override;

    Pattern pattern;
    PatternHeader header;
    juce::TextButton cloneButton;
    juce::TextButton deleteButton;
};
} // namespace syntra
