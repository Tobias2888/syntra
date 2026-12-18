#pragma once

#include "ui/Controls.h"
#include "ui/Icons.h"
#include "ui/Shortcuts.h"

#include "ui/ToggleSweep.h"

namespace syntra
{
class ModeSwitch;

class Toolbar final : public ModelView, private juce::Timer
{
public:
    explicit Toolbar (UiContext& context);
    ~Toolbar() override;

    enum class Section
    {
        Transport,
        PlayMode,
        Tempo,
        Patterns,
        Panels,
        Volume
    };

    std::function<void (PanelId)> onTogglePanel;

    juce::Rectangle<int> getArea (Section section) const;

    void setPanelState (PanelId id, bool open);
    void showShortcuts (bool spacePauses);
    void setDefaultVolume (int decibels);
    void setVolumeUndoable (bool canUndo) { canUndoVolume = canUndo; }
    void stepPattern (int direction);
    void togglePlayMode();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    bool canUndoVolume = true;

    void modelChanged() override;
    bool showsNotes() const override { return false; }
    void valuesChanged() override;
    void automationMoved() override;
    bool showsValue (const juce::ValueTree& tree, const juce::Identifier& property) const override;
    void timerCallback() override;
    void showRecordHint();

    std::unique_ptr<ModeSwitch> modeSwitch;
    IconButton playButton;
    IconButton stopButton;
    IconButton recordButton;
    IconButton recordMenuButton;
    IconButton metronomeButton;
    ValueBox tempo;
    juce::TextButton signatureButton;
    juce::ComboBox patternBox;
    IconButton previousPattern;
    IconButton nextPattern;
    IconButton browserButton;
    IconButton playlistButton;
    IconButton rackButton;
    IconButton pianoButton;
    IconButton mixerButton;
    IconButton instrumentButton;
    Knob masterVolume;
    LevelMeter masterMeter;
    juce::Rectangle<int> positionArea;
    juce::Rectangle<int> tempoLabelArea;
    juce::Rectangle<int> cpuArea;
    juce::String positionText;
    int cpuPercent = 0;
    ToggleSweep sweep{*this, ToggleSweep::Direction::Horizontal};
};
} // namespace syntra
