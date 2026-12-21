#pragma once

#include "ui/Icons.h"
#include "ui/KeyboardCursor.h"
#include "ui/ParameterControls.h"
#include "ui/PlayHelperView.h"
#include "ui/UserPresets.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace syntra
{
class InstrumentPanel final : public ModelView,
                              private ParameterHost,
                              private juce::Timer,
                              private juce::MidiKeyboardState::Listener,
                              private UiContext::NoteListener
{
public:
    explicit InstrumentPanel (UiContext& context);
    ~InstrumentPanel() override;

    bool arrowPressed (juce::Point<int> direction, const juce::ModifierKeys& mods) override { return cursor.move (direction, mods); }
    bool enterPressed() override { return cursor.press(); }
    bool escapePressed() override { return cursor.goBack(); }
    void hideKeyCursor() override { cursor.hide(); }

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override { cursor.paint (g); }
    void resized() override;
    void lookAndFeelChanged() override;

    juce::Component* findControl (const juce::String& parameterId) const { return controls.findControl (parameterId); }
    PlayHelperView& getPlayHelper() { return playHelper; }
    void loadPreset (int index);
    bool isKeyShown (int key) const;
    PresetMenu& getOwnPresets() { return ownPresets; }

private:
    void modelChanged() override;
    bool showsNotes() const override { return false; }
    void timerCallback() override;
    void handleNoteOn (juce::MidiKeyboardState* source, int channel, int key, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState* source, int channel, int key, float velocity) override;

    void noteChanged (const juce::String& noteChannel, int key, bool isDown) override;
    void showHeldNotes();

    BuiltinProcessor* getProcessor() const override;
    void beginChange (const juce::String& editName, bool continuesEdit) override;
    void commitChange() override;
    juce::String getTargetOwner() const override { return "channel:" + channelId; }
    void rebuild();
    void refresh();
    void stepPreset (int offset);
    void layoutSections();
    std::vector<KeyTarget> getKeyTargets();
    bool showsPlugin() const;
    void showMissingSounds();
    void paintPlugin (juce::Graphics& g, const Channel& channel);

    juce::String channelId;
    juce::String typeId;
    juce::String stateBefore;
    ParameterSections controls;
    PlayHelperView playHelper;
    juce::Component content;
    juce::Viewport viewport;
    juce::ComboBox presetBox;
    IconButton previousPreset;
    IconButton nextPreset;
    PresetMenu ownPresets;
    IconButton helperButton;
    IconButton soundButton;
    juce::TextButton openButton;
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard;
    juce::String playingChannel;
    std::set<int> playingKeys;
    bool mirroring = false;
    bool needsSounds = false;
    KeyboardCursor cursor{*this, [this] { return getKeyTargets(); }};
};
} // namespace syntra
