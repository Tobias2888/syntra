#pragma once

#include "content/PackLibrary.h"
#include "ui/PrimaryButton.h"
#include "ui/UiContext.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace syntra
{
class PackMaker final : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::ChangeListener,
                        private juce::MidiKeyboardState::Listener
{
public:
    explicit PackMaker (UiContext& context);
    ~PackMaker() override;

    static juce::DialogWindow* launch (UiContext& context, juce::Component& centre, const juce::String& packId);

    void showPack (const juce::String& id);
    void showInstrument (const juce::String& id);
    void importPack (const juce::File& file);
    const juce::String& getPackId() const { return packId; }
    const juce::String& getInstrumentId() const { return instrumentId; }
    void setKeySound (int key, const juce::File& file);

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

private:
    class NameList;
    class OctaveKeys;

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void handleNoteOn (juce::MidiKeyboardState*, int, int key, float) override;
    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override {}

    const SoundPack* getPack() const { return PackLibrary::getInstance().find (packId); }
    const PackInstrument* getInstrument() const;
    std::optional<KeySounds> getKeySounds() const;
    void refresh();
    void addInstrumentKeys();
    void changeInstrument (const std::function<void (PackInstrument&)>& edit);
    void addPack();
    void addInstrument();
    void chooseSounds();
    void chooseKeySound (int key);
    void showKeyMenu (int key);
    void playKey (int key);
    void chooseImport();
    void chooseExport();
    void askToDeletePack();
    void askToReplace (const SoundPack& pack, const juce::File& file);
    void finishImport (const SoundPack& pack, const juce::File& file);
    void showError (const juce::String& title, const juce::String& message);
    void ask (const juce::String& title, const juce::String& message, const juce::String& action, std::function<void()> onAccept);

    UiContext& context;
    juce::String packId;
    juce::String instrumentId;
    std::unique_ptr<NameList> packList;
    std::unique_ptr<NameList> soundList;
    std::unique_ptr<NameList> instrumentList;
    std::unique_ptr<OctaveKeys> octave;
    juce::TextButton newPackButton;
    juce::TextButton importButton;
    juce::TextButton deleteButton;
    PrimaryButton exportButton;
    juce::TextButton addSoundsButton;
    juce::TextButton newInstrumentButton;
    juce::TextEditor packName;
    juce::TextEditor packAuthor;
    juce::TextEditor instrumentName;
    juce::ToggleButton playsToEnd;
    juce::ComboBox instrumentKey;
    juce::MidiKeyboardState keyboardState;
    juce::MidiKeyboardComponent keyboard;
    juce::Rectangle<int> nameLabel;
    juce::Rectangle<int> authorLabel;
    juce::Rectangle<int> soundsLabel;
    juce::Rectangle<int> instrumentsLabel;
    juce::Rectangle<int> keyLabel;
    juce::Rectangle<int> keysHint;
    juce::Rectangle<int> emptyArea;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ScopedMessageBox messageBox;
};
} // namespace syntra
