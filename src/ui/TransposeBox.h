#pragma once

#include "ui/Transposition.h"
#include "ui/UiContext.h"

namespace syntra
{
class TransposeBox final : public juce::Component
{
public:
    TransposeBox (UiContext& context, const std::vector<Note>& notes, bool onlySelection);
    ~TransposeBox() override;

    std::function<void()> onClose;

    void accept();
    void cancel();

    juce::ComboBox& getTypeBox() { return typeBox; }
    juce::ComboBox& getSourceBox() { return sourceBox; }
    juce::ComboBox& getTargetBox() { return targetBox; }
    juce::Button& getAcceptButton() { return acceptButton; }
    bool isGuessing() const { return isGuess; }

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    struct Target
    {
        Note note;
        int key;
    };

    void chooseSource();
    void apply();
    void restore();
    int getShift() const;
    Scale getNewScale() const;
    juce::String describeShift() const;

    UiContext& context;
    std::vector<Target> targets;
    juce::String channelId;
    Scale channelScale;
    Scale source;
    int targetRoot = 0;
    bool movesScale = false;
    bool isGuess = false;
    bool hasChosenTarget = false;
    bool isPreviewing = true;
    juce::String subject;
    juce::ComboBox typeBox;
    juce::ComboBox sourceBox;
    juce::ComboBox targetBox;
    juce::TextButton cancelButton;
    juce::TextButton acceptButton;
};
} // namespace syntra
