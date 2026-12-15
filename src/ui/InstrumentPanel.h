#pragma once

#include "engine/BuiltinProcessor.h"
#include "ui/Icons.h"
#include "ui/KeyboardCursor.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace syntra
{
class InstrumentPanel final : public ModelView,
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

    juce::Component* findControl (const juce::String& parameterId) const;
    void loadPreset (int index);
    bool isKeyShown (int key) const;

private:
    class Control;
    class KnobControl;
    class WaveControl;
    class ChoiceControl;
    class ToggleControl;
    class EnvelopeView;
    class Section;

    void modelChanged() override;
    void timerCallback() override;
    void handleNoteOn (juce::MidiKeyboardState* source, int channel, int key, float velocity) override;
    void handleNoteOff (juce::MidiKeyboardState* source, int channel, int key, float velocity) override;

    void noteChanged (const juce::String& noteChannel, int key, bool isDown) override;
    void showHeldNotes();

    BuiltinProcessor* getProcessor() const;
    void rebuild();
    void refresh();
    void stepPreset (int offset);
    void layoutSections();
    void beginChange (const juce::String& editName);
    void commitChange();
    std::vector<KeyTarget> getKeyTargets();

    juce::String channelId;
    juce::String typeId;
    juce::String stateBefore;
    std::vector<std::unique_ptr<Section>> sections;
    juce::Component sectionContainer;
    juce::Viewport viewport;
    juce::ComboBox presetBox;
    IconButton previousPreset;
    IconButton nextPreset;
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard;
    juce::String playingChannel;
    std::set<int> playingKeys;
    bool mirroring = false;
    KeyboardCursor cursor{*this, [this] { return getKeyTargets(); }};
};
} // namespace syntra
