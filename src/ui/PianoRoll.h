#pragma once

#include "ui/Controls.h"
#include "ui/EditTools.h"
#include "ui/Icons.h"
#include "ui/NoteLane.h"

#include <set>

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
    void showStart();
    bool escapePressed() override;
    void hideKeyCursor() override;
    bool shortcutPressed (const juce::KeyPress& key) override;
    /** Runs an entry of the Tools menu (1 = quick quantize ... 8 = move into the scale, 9 = arpeggiate). */
    bool runTool (int tool);
    NoteToolWindow* getToolWindow() const;
    /** Chooses the chord stamp (-1 = none, otherwise a notetools::Chord). */
    void setChord (int chord);
    void setLane (NoteLane lane);
    void toggleSlideMode();
    void toggleMeetingPiano();
    void followPlayback();
    std::set<int> getPlayingKeys() const;
    bool handleToolKey (const juce::KeyPress& key) override;
    ToolStrip& getTools() { return tools; }
    juce::Button& getTransposeButton() { return transposeButton; }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    std::vector<Channel> getListedChannels() const;

    juce::ComboBox channelBox;
    juce::ComboBox snapBox;
    juce::ComboBox scaleBox;
    juce::ComboBox rootBox;
    juce::ComboBox chordBox;
    IconButton slideButton;
    IconButton transposeButton;
    ToolStrip tools;
    IconButton noteToolsButton;
    IconButton pianoButton;
    std::unique_ptr<PianoRollCanvas> canvas;
};
} // namespace syntra
