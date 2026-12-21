#pragma once

#include "ui/Icons.h"
#include "ui/PopupBox.h"
#include "ui/PrimaryButton.h"
#include "ui/SoundReplacement.h"
#include "ui/SoundView.h"

namespace syntra
{
class SoundEditor final : public juce::Component, private juce::Timer
{
public:
    SoundEditor (UiContext& context, const SoundTarget& target);
    ~SoundEditor() override;

    enum class Tool
    {
        Cut,
        Copy,
        Paste,
        CutOut,
        Keep,
        Silence,
        FadeIn,
        FadeOut,
        Loud,
        Reverse,
        Trim
    };

    static juce::DialogWindow* launch (UiContext& context, juce::Component& centre, const SoundTarget& target, juce::String& error);

    std::function<void()> onClose;

    juce::Result open();
    SoundDocument& getDocument() { return document; }
    SoundView& getView() { return view; }
    void use (Tool tool);
    void changeVolume (float decibels);
    void removeNoise (float strength, bool usesSelection, bool silencesPauses);
    void undo();
    void redo();
    void togglePlay();
    juce::Result apply();
    void askToClose();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    class NoiseBox;

    struct ToolButton
    {
        std::unique_ptr<juce::TextButton> button;
        bool needsSelection = false;
        bool startsGroup = false;
    };

    juce::TextButton& addTool (const juce::String& name, const juce::String& tooltip, bool needsSelection, std::function<void()> action);
    void addTools();
    void showVolumeMenu();
    void showNoiseBox();
    void edited();
    void refresh();
    void play (int start);
    void stop();
    void timerCallback() override;
    SampleRange getEditedRange() const;
    juce::String getStatus() const;
    void chooseFile();
    void finish();
    void showError (const juce::String& message);
    int layoutTools (int width, bool places);

    UiContext& context;
    SoundTarget target;
    juce::File source;
    SoundDocument document;
    SoundView view;
    IconButton playButton;
    juce::TextButton undoButton;
    juce::TextButton redoButton;
    std::vector<ToolButton> tools;
    juce::TextButton* noiseButton = nullptr;
    juce::TextButton* volumeButton = nullptr;
    juce::TextButton* pasteButton = nullptr;
    juce::TextButton smallerButton{"-"};
    juce::TextButton largerButton{"+"};
    IconButton fitButton;
    juce::ToggleButton othersButton;
    juce::TextButton saveButton;
    juce::TextButton cancelButton;
    PrimaryButton applyButton;
    juce::Rectangle<int> statusArea;
    std::optional<juce::Range<double>> usedPart;
    std::unique_ptr<juce::TemporaryFile> playedFile;
    std::optional<SampleRange> played;
    double playedSince = 0.0;
    PopupBox noiseBox;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ScopedMessageBox messageBox;
    juce::TooltipWindow tooltips{this, 600};
};
} // namespace syntra
