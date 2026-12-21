#pragma once

#include "ui/Controls.h"
#include "ui/EditTools.h"
#include "ui/Icons.h"
#include "ui/NoteStage.h"
#include "ui/PopupBox.h"

namespace syntra
{
class PatternPicker;
class PlaylistCanvas;

class PlaylistView final : public ModelView
{
public:
    explicit PlaylistView (UiContext& context);
    ~PlaylistView() override;

    void renameSelectedPattern();
    void showAutomation (const juce::String& automationId);
    void showTempo();
    void toggleStretch();
    void setShowingNotes (bool shouldShow);
    bool isShowingNotes() const { return viewButton.getToggleState(); }
    void toggleMeetingPiano();
    void togglePiano();
    ToolStrip& getTools() { return tools; }
    NoteStage& getStage() { return *stage; }
    void lightTracks (const TransportState& transport);
    float getTrackLight (int track) const;
    juce::Rectangle<int> getPatternsArea() const;
    juce::Rectangle<int> getPatternArea (const juce::String& patternId) const;
    juce::Rectangle<int> getClipArea (int track, juce::Range<juce::int64> ticks) const;
    void showStart();
    bool handleToolKey (const juce::KeyPress& key) override;
    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override;
    bool runCommand (EditCommand command) override;
    bool enterPressed() override;
    bool escapePressed() override;
    void hideKeyCursor() override;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;

private:
    void modelChanged() override;
    void valuesChanged() override;
    bool showsValue (const juce::ValueTree& tree, const juce::Identifier& property) const override;
    void showStage (bool showsPiano, bool meetsPiano);
    bool stepPattern (int offset, bool move);

    juce::Viewport pickerViewport;
    std::unique_ptr<PatternPicker> picker;
    juce::TextButton addPatternButton;
    IconButton addSheetButton;
    juce::ComboBox snapBox;
    juce::TextButton tempoButton;
    juce::TextButton stretchButton;
    IconButton stretchArrow;
    PopupBox stretchBox;
    std::unique_ptr<PlaylistCanvas> canvas;
    ToolStrip tools;
    std::unique_ptr<NoteStage> stage;
    juce::TextButton viewButton;
    juce::TextButton pianoButton;
    juce::TextButton meetButton;
    bool pickerKeys = false;
    bool pickerActive = true;
};
} // namespace syntra
