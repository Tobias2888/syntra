#pragma once

#include "ui/Controls.h"
#include "ui/Icons.h"

namespace syntra
{
class PianoRollCanvas;
class NoteToolWindow;

class PianoRoll final : public ModelView
{
public:
    explicit PianoRoll (UiContext& context);
    ~PianoRoll() override;

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;
    bool enterPressed() override;
    bool escapePressed() override;
    void hideKeyCursor() override;
    bool shortcutPressed (const juce::KeyPress& key) override;
    /** Runs an entry of the Tools menu (1 = quick quantize ... 8 = move into the scale). */
    bool runTool (int tool);
    NoteToolWindow* getToolWindow() const;
    void toggleSlideMode();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    std::vector<Channel> getListedChannels() const;

    juce::ComboBox channelBox;
    juce::ComboBox snapBox;
    juce::ComboBox scaleBox;
    juce::ComboBox rootBox;
    IconButton slideButton;
    juce::TextButton toolsButton{TRANS ("Tools")};
    std::unique_ptr<PianoRollCanvas> canvas;
};
} // namespace syntra
