#pragma once

#include "ui/Controls.h"

namespace syntra
{
class PianoRollCanvas;

class PianoRoll final : public ModelView
{
public:
    explicit PianoRoll (UiContext& context);
    ~PianoRoll() override;

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;

    juce::ComboBox channelBox;
    juce::ComboBox snapBox;
    std::unique_ptr<PianoRollCanvas> canvas;
};
} // namespace syntra
