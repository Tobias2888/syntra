#include "ui/SoundEditor.h"

#include "ui/Assets.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 1100;
    constexpr int kHeight = 540;
    constexpr int kMinimumWidth = 640;
    constexpr int kMinimumHeight = 380;
    constexpr int kMargin = 10;
    constexpr int kButtonHeight = 28;
    constexpr int kGap = 4;
    constexpr int kGroupGap = 14;
    constexpr int kStatusHeight = 22;
    constexpr int kFooterHeight = 30;
    constexpr int kRefreshHz = 40;
    constexpr double kLongestPlay = 55.0;
    constexpr double kZoomStep = 1.6;
    constexpr int kAccepted = 1;
    constexpr double kUsualStrength = 60.0;

    struct Clipboard
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
    };

    Clipboard& getClipboard()
    {
        static Clipboard clipboard;
        return clipboard;
    }

    class SoundWindow final : public juce::DialogWindow
    {
    public:
        SoundWindow (const juce::String& title, juce::Colour colour, std::unique_ptr<SoundEditor> editor)
            : DialogWindow (title, colour, true, true)
        {
            editor->onClose = [this] { exitModalState (0); };
            setUsingNativeTitleBar (true);
            setResizable (true, false);
            setResizeLimits (kMinimumWidth, kMinimumHeight, 10000, 10000);
            setContentOwned (editor.release(), true);
        }

        void closeButtonPressed() override { static_cast<SoundEditor*> (getContentComponent())->askToClose(); }
        bool escapeKeyPressed() override { return true; }
    };
} // namespace

class SoundEditor::NoiseBox final : public juce::Component
{
public:
    NoiseBox (SoundEditor& owner, bool hasSelection) : button (TRANS ("Remove noise"))
    {
        strength.setRange (5.0, 100.0, 1.0);
        strength.setValue (kUsualStrength, juce::dontSendNotification);
        strength.setSliderStyle (juce::Slider::LinearHorizontal);
        strength.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22);
        strength.setTextValueSuffix (" %");
        strength.setWantsKeyboardFocus (false);
        useSelection.setButtonText (TRANS ("The selected part is only noise"));
        useSelection.setEnabled (hasSelection);
        useSelection.setTooltip (
            TRANS ("Select a spot where only the noise can be heard first. SYNTRA then knows exactly what to remove."));
        silencePauses.setButtonText (TRANS ("Make pauses completely silent"));
        button.onClick = [this, &owner]
        {
            const float amount = static_cast<float> (strength.getValue() / 100.0);
            const bool uses = useSelection.getToggleState();
            const bool silences = silencePauses.getToggleState();
            owner.noiseBox.dismiss();
            owner.removeNoise (amount, uses, silences);
        };
        for (juce::Component* child : std::initializer_list<juce::Component*>{&strength, &useSelection, &silencePauses, &button})
        {
            addAndMakeVisible (*child);
        }
        setSize (330, 216);
    }

    void paint (juce::Graphics& g) override
    {
        juce::Rectangle<int> area = getLocalBounds().reduced (12);
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (12.5f));
        g.drawFittedText (TRANS ("Removes hiss, hum and fan noise from the whole sound. If it starts to sound watery, use less strength."),
                          area.removeFromTop (48), juce::Justification::topLeft, 3);
        g.setColour (findColour (themeText));
        g.drawText (TRANS ("Strength"), area.removeFromTop (18), juce::Justification::centredLeft);
    }

    void resized() override
    {
        juce::Rectangle<int> area = getLocalBounds().reduced (12).withTrimmedTop (66);
        strength.setBounds (area.removeFromTop (26));
        useSelection.setBounds (area.removeFromTop (26));
        silencePauses.setBounds (area.removeFromTop (26));
        button.setBounds (area.removeFromBottom (kButtonHeight));
    }

private:
    juce::Slider strength;
    juce::ToggleButton useSelection;
    juce::ToggleButton silencePauses;
    PrimaryButton button;
};

SoundEditor::SoundEditor (UiContext& c, const SoundTarget& t)
    : context (c)
    , target (t)
    , view (document)
    , playButton (Icon::Play, TRANS ("Play from the cursor or play the selection") + " (" + TRANS ("Space") + ")")
    , undoButton (TRANS ("Undo"))
    , redoButton (TRANS ("Redo"))
    , fitButton (Icon::Maximise, TRANS ("Show the whole sound"))
    , saveButton (TRANS ("Save as..."))
    , cancelButton (TRANS ("Cancel"))
    , applyButton (TRANS ("Use in the song"))
{
    setWantsKeyboardFocus (true);
    playButton.onClick = [this] { togglePlay(); };
    undoButton.setTooltip ("Ctrl+Z");
    undoButton.onClick = [this] { undo(); };
    redoButton.setTooltip ("Ctrl+Y");
    redoButton.onClick = [this] { redo(); };
    smallerButton.setTooltip (TRANS ("Zoom out") + " (Ctrl+" + TRANS ("mouse wheel") + ")");
    smallerButton.onClick = [this] { view.zoom (1.0 / kZoomStep); };
    largerButton.setTooltip (TRANS ("Zoom in") + " (Ctrl+" + TRANS ("mouse wheel") + ")");
    largerButton.onClick = [this] { view.zoom (kZoomStep); };
    fitButton.onClick = [this] { view.showAll(); };
    saveButton.setTooltip (TRANS ("Saves the result as a new file. The original file is never changed."));
    saveButton.onClick = [this] { chooseFile(); };
    cancelButton.onClick = [this] { askToClose(); };
    applyButton.setTooltip (TRANS ("Puts the edited sound into the song. The original file is never changed."));
    applyButton.onClick = [this] { finish(); };
    for (juce::Button* button : std::initializer_list<juce::Button*>{&playButton, &undoButton, &redoButton, &smallerButton, &largerButton,
                                                                     &fitButton, &othersButton, &saveButton, &cancelButton, &applyButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }
    addTools();
    view.onSelectionChanged = [this] { refresh(); };
    view.onCursorPlaced = [this]
    {
        if (played.has_value())
        {
            play (view.getCursor());
        }
    };
    addAndMakeVisible (view);

    const int numOthers = countOtherClips (context.project, target);
    othersButton.setButtonText (TRANS ("Also change the other clips with this sound") + " (" + juce::String (numOthers) + ")");
    othersButton.setVisible (numOthers > 0);
    applyButton.setVisible (target.kind != SoundTarget::Kind::File);
    setSize (kWidth, kHeight);
    refresh();
}

SoundEditor::~SoundEditor() { stop(); }

juce::Result SoundEditor::open()
{
    source = findSoundFile (context, target);
    const juce::Result loaded = document.load (source);
    if (loaded.failed())
        return loaded;

    if (target.kind == SoundTarget::Kind::Clip)
    {
        for (const Clip& clip : context.project.getClips())
        {
            if (clip.getId() == target.id)
            {
                const juce::Range<double> seconds = getClipSeconds (context.project, clip);
                usedPart = juce::Range<double> (seconds.getStart() * document.getSampleRate(), seconds.getEnd() * document.getSampleRate());
            }
        }
    }
    view.soundChanged();
    edited();
    return loaded;
}

juce::DialogWindow* SoundEditor::launch (UiContext& context, juce::Component& centre, const SoundTarget& target, juce::String& error)
{
    std::unique_ptr<SoundEditor> editor = std::make_unique<SoundEditor> (context, target);
    const juce::Result opened = editor->open();
    if (opened.failed())
    {
        error = TRANS (opened.getErrorMessage());
        return nullptr;
    }

    SoundEditor* content = editor.get();
    const juce::String title = TRANS ("Edit sound") + " - " + editor->source.getFileNameWithoutExtension();
    std::unique_ptr<SoundWindow> window = std::make_unique<SoundWindow> (title, centre.findColour (themePanel), std::move (editor));
    window->centreAroundComponent (&centre, window->getWidth(), window->getHeight());
    window->setVisible (true);
    window->enterModalState (true, nullptr, true);
    content->grabKeyboardFocus();
    return window.release();
}

juce::TextButton& SoundEditor::addTool (const juce::String& name, const juce::String& tooltip, bool needsSelection,
                                        std::function<void()> action)
{
    ToolButton tool;
    tool.button = std::make_unique<juce::TextButton> (name);
    tool.needsSelection = needsSelection;
    tool.button->setTooltip (tooltip);
    tool.button->setWantsKeyboardFocus (false);
    tool.button->onClick = std::move (action);
    addAndMakeVisible (*tool.button);
    tools.push_back (std::move (tool));
    return *tools.back().button;
}

void SoundEditor::addTools()
{
    const auto run = [this] (Tool tool) { return [this, tool] { use (tool); }; };
    addTool (TRANS ("Cut out"), TRANS ("Removes the selected part and closes the gap") + " (" + TRANS ("Del") + ")", true,
             run (Tool::CutOut));
    addTool (TRANS ("Keep only this"), TRANS ("Removes everything except the selected part"), true, run (Tool::Keep));
    addTool (TRANS ("Silence"), TRANS ("Makes the selected part silent without changing the length"), true, run (Tool::Silence));
    addTool (TRANS ("Trim silence"), TRANS ("Removes the silence at the start and the end"), false, run (Tool::Trim));
    pasteButton = &addTool (TRANS ("Paste"), TRANS ("Inserts the copied part at the cursor") + " (Ctrl+V)", false, run (Tool::Paste));
    addTool (TRANS ("Fade in"), TRANS ("The selected part gets louder bit by bit"), true, run (Tool::FadeIn));
    tools.back().startsGroup = true;
    addTool (TRANS ("Fade out"), TRANS ("The selected part gets quieter bit by bit"), true, run (Tool::FadeOut));
    volumeButton = &addTool (TRANS ("Volume"), TRANS ("Makes the selected part or the whole sound louder or quieter"), false,
                             [this] { showVolumeMenu(); });
    addTool (TRANS ("Reverse"), TRANS ("Plays the selected part or the whole sound backwards"), false, run (Tool::Reverse));
    noiseButton = &addTool (TRANS ("Remove noise") + "...", TRANS ("Removes hiss, hum and fan noise"), false, [this] { showNoiseBox(); });
    tools.back().startsGroup = true;
}

SampleRange SoundEditor::getEditedRange() const
{
    return view.getSelection().isEmpty() ? SampleRange (0, document.getLength()) : view.getSelection();
}

void SoundEditor::use (Tool tool)
{
    const SampleRange selection = view.getSelection();
    const bool needsSelection = tool != Tool::Paste && tool != Tool::Loud && tool != Tool::Reverse && tool != Tool::Trim;
    if (needsSelection && selection.isEmpty())
        return;

    SampleRange next = selection;
    switch (tool)
    {
    case Tool::Copy:
        getClipboard() = {copyPart (document.getAudio(), selection), document.getSampleRate()};
        refresh();
        return;
    case Tool::Cut:
        getClipboard() = {copyPart (document.getAudio(), selection), document.getSampleRate()};
        document.remove (selection);
        next = SampleRange::emptyRange (selection.getStart());
        break;
    case Tool::Paste:
    {
        const Clipboard& clipboard = getClipboard();
        if (clipboard.audio.getNumSamples() == 0)
            return;

        const int previous = document.getLength();
        document.insert (selection.getStart(), clipboard.audio, clipboard.sampleRate);
        next = SampleRange::withStartAndLength (selection.getStart(), document.getLength() - previous);
        break;
    }
    case Tool::CutOut:
        document.remove (selection);
        next = SampleRange::emptyRange (selection.getStart());
        break;
    case Tool::Keep:
        document.keep (selection);
        next = {};
        break;
    case Tool::Silence:
        document.silence (selection);
        break;
    case Tool::FadeIn:
    case Tool::FadeOut:
        document.fade (selection, tool == Tool::FadeIn);
        break;
    case Tool::Loud:
        document.maximise (getEditedRange());
        break;
    case Tool::Reverse:
        document.reverse (getEditedRange());
        break;
    case Tool::Trim:
        if (!document.trimSilence())
            return;

        next = {};
        break;
    }
    edited();
    view.setSelection (next);
}

void SoundEditor::changeVolume (float decibels)
{
    document.changeVolume (getEditedRange(), juce::Decibels::decibelsToGain (decibels));
    edited();
}

void SoundEditor::removeNoise (float strength, bool usesSelection, bool silencesPauses)
{
    juce::MouseCursor::showWaitCursor();
    const bool hasNoise = usesSelection && !view.getSelection().isEmpty();
    document.removeNoise ({strength, hasNoise ? std::optional<SampleRange> (view.getSelection()) : std::nullopt, silencesPauses});
    juce::MouseCursor::hideWaitCursor();
    edited();
}

void SoundEditor::undo()
{
    document.undo();
    edited();
}

void SoundEditor::redo()
{
    document.redo();
    edited();
}

void SoundEditor::edited()
{
    stop();
    view.soundChanged();
    if (usedPart.has_value())
    {
        view.setUsedPart (SampleRange (juce::roundToInt (document.mapStart (usedPart->getStart())),
                                       juce::roundToInt (document.mapEnd (usedPart->getEnd()))));
    }
    refresh();
}

void SoundEditor::refresh()
{
    const bool hasSelection = !view.getSelection().isEmpty();
    for (const ToolButton& tool : tools)
    {
        tool.button->setEnabled (!tool.needsSelection || hasSelection);
    }
    pasteButton->setEnabled (getClipboard().audio.getNumSamples() > 0);
    undoButton.setEnabled (document.canUndo());
    redoButton.setEnabled (document.canRedo());
    applyButton.setEnabled (document.hasChanges());
    playButton.setIcon (played.has_value() ? Icon::Stop : Icon::Play);
    repaint (statusArea);
}

void SoundEditor::togglePlay()
{
    if (played.has_value())
    {
        stop();
        refresh();
        return;
    }

    play (view.getCursor() < document.getLength() ? view.getCursor() : 0);
}

void SoundEditor::play (int start)
{
    stop();
    const int end = view.getSelection().isEmpty() ? document.getLength() : view.getSelection().getEnd();
    const int longest = static_cast<int> (kLongestPlay * document.getSampleRate());
    const SampleRange range (start, juce::jmin (end, start + longest));
    playedFile = std::make_unique<juce::TemporaryFile> (".wav");
    if (range.isEmpty() || saveSound (copyPart (document.getAudio(), range), document.getSampleRate(), playedFile->getFile()).failed())
        return;

    context.stopSound();
    context.engine.previewFile (playedFile->getFile());
    played = range;
    playedSince = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (kRefreshHz);
    refresh();
}

void SoundEditor::stop()
{
    stopTimer();
    if (played.has_value())
    {
        context.engine.stopPreview();
    }
    played.reset();
    playedFile.reset();
    view.setPlayhead (std::nullopt);
}

void SoundEditor::timerCallback()
{
    const double seconds = (juce::Time::getMillisecondCounterHiRes() - playedSince) * 0.001;
    const int sample = played->getStart() + juce::roundToInt (seconds * document.getSampleRate());
    if (sample < played->getEnd())
    {
        view.setPlayhead (sample);
        return;
    }

    const int end = played->getEnd();
    const int wanted = view.getSelection().isEmpty() ? document.getLength() : view.getSelection().getEnd();
    if (end < wanted && played->getLength() >= static_cast<int> (kLongestPlay * document.getSampleRate()))
    {
        play (end);
        return;
    }

    stop();
    refresh();
}

void SoundEditor::showVolumeMenu()
{
    juce::PopupMenu menu;
    const juce::Component::SafePointer<SoundEditor> self (this);
    const std::array<std::pair<juce::String, float>, 4> steps{{{TRANS ("Much louder") + " (+6 dB)", 6.0f},
                                                               {TRANS ("Louder") + " (+3 dB)", 3.0f},
                                                               {TRANS ("Quieter") + " (-3 dB)", -3.0f},
                                                               {TRANS ("Much quieter") + " (-6 dB)", -6.0f}}};
    menu.addItem (TRANS ("As loud as possible"),
                  [self]
                  {
                      if (self != nullptr)
                      {
                          self->use (Tool::Loud);
                      }
                  });
    menu.addSeparator();
    for (const std::pair<juce::String, float>& step : steps)
    {
        menu.addItem (step.first,
                      [self, decibels = step.second]
                      {
                          if (self != nullptr)
                          {
                              self->changeVolume (decibels);
                          }
                      });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (volumeButton));
}

void SoundEditor::showNoiseBox()
{
    noiseBox.show (*this, noiseButton->getBounds(), std::make_unique<NoiseBox> (*this, !view.getSelection().isEmpty()));
}

juce::Result SoundEditor::apply()
{
    const juce::Result result = replaceSound (context, target, document, othersButton.isVisible() && othersButton.getToggleState());
    if (result.wasOk())
    {
        document.set (juce::AudioBuffer<float> (document.getAudio()), document.getSampleRate());
        usedPart.reset();
        view.setUsedPart (std::nullopt);
        edited();
    }
    return result;
}

void SoundEditor::finish()
{
    const juce::Result result = apply();
    if (result.failed())
    {
        showError (TRANS (result.getErrorMessage()));
        return;
    }

    juce::NullCheckedInvocation::invoke (onClose);
}

void SoundEditor::chooseFile()
{
    const juce::File folder = target.kind == SoundTarget::Kind::File && source.getParentDirectory().hasWriteAccess()
                                  ? source.getParentDirectory()
                                  : context.getRecordingFolder();
    const juce::File proposal = folder.getNonexistentChildFile (source.getFileNameWithoutExtension() + " " + TRANS ("edited"), ".wav");
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Save as..."), proposal, "*.wav");
    const juce::Component::SafePointer<SoundEditor> self (this);
    const int options = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                      juce::FileBrowserComponent::warnAboutOverwriting;
    chooser->launchAsync (options,
                          [self] (const juce::FileChooser& chosen)
                          {
                              if (self == nullptr || chosen.getResult() == juce::File())
                                  return;

                              const juce::File file = chosen.getResult().withFileExtension (".wav");
                              const juce::Result saved =
                                  file == self->source ? juce::Result::fail ("Choose another name to keep the original sound")
                                                       : self->document.save (file);
                              if (saved.failed())
                              {
                                  self->showError (TRANS (saved.getErrorMessage()));
                                  return;
                              }
                              if (self->target.kind == SoundTarget::Kind::File)
                              {
                                  juce::NullCheckedInvocation::invoke (self->onClose);
                              }
                          });
}

void SoundEditor::askToClose()
{
    if (!document.hasChanges())
    {
        juce::NullCheckedInvocation::invoke (onClose);
        return;
    }

    const juce::MessageBoxOptions options =
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle (TRANS ("Close without keeping the changes?"))
            .withMessage (TRANS ("Your changes to this sound have not been used yet."))
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Discard changes"), kAccepted))
            .withButton (juce::MessageBoxButtonOptions (TRANS ("Keep editing"), 0).withRole (juce::MessageBoxButtonRole::cancel))
            .withParentComponent (this);
    messageBox = juce::AlertWindow::showScopedAsync (options,
                                                     [self = juce::Component::SafePointer<SoundEditor> (this)] (int result)
                                                     {
                                                         if (self != nullptr && result == kAccepted)
                                                         {
                                                             juce::NullCheckedInvocation::invoke (self->onClose);
                                                         }
                                                     });
}

void SoundEditor::showError (const juce::String& message)
{
    const juce::MessageBoxOptions options =
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::WarningIcon)
            .withTitle (TRANS ("Edit sound"))
            .withMessage (message)
            .withButton (juce::MessageBoxButtonOptions (TRANS ("OK"), 0).withRole (juce::MessageBoxButtonRole::cancel))
            .withParentComponent (this);
    messageBox = juce::AlertWindow::showScopedAsync (options, [] (int) {});
}

bool SoundEditor::keyPressed (const juce::KeyPress& key)
{
    const juce::ModifierKeys mods = key.getModifiers();
    const juce::juce_wchar letter = juce::CharacterFunctions::toUpperCase (static_cast<juce::juce_wchar> (key.getKeyCode()));
    if (key.isKeyCode (juce::KeyPress::escapeKey))
    {
        if (view.getSelection().isEmpty())
        {
            askToClose();
            return true;
        }

        view.setSelection (SampleRange::emptyRange (view.getCursor()));
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::spaceKey))
    {
        togglePlay();
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey))
    {
        use (Tool::CutOut);
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::leftKey) || key.isKeyCode (juce::KeyPress::rightKey))
    {
        view.moveCursor (key.isKeyCode (juce::KeyPress::leftKey) ? -1 : 1, mods.isShiftDown());
        return true;
    }
    if (!mods.isCommandDown() || mods.isAltDown())
        return false;

    switch (letter)
    {
    case 'Z':
        if (mods.isShiftDown())
        {
            redo();
            return true;
        }

        undo();
        return true;
    case 'Y':
        redo();
        return true;
    case 'A':
        view.setSelection ({0, document.getLength()});
        return true;
    case 'X':
        use (Tool::Cut);
        return true;
    case 'C':
        use (Tool::Copy);
        return true;
    case 'V':
        use (Tool::Paste);
        return true;
    default:
        return false;
    }
}

juce::String SoundEditor::getStatus() const
{
    const double rate = document.getSampleRate();
    const juce::String length = TRANS ("Length") + ": " + juce::String (document.getLength() / rate, 2) + " s";
    if (view.getSelection().isEmpty())
        return length + "      " + TRANS ("Drag over the wave to select a part.");

    return length + "      " + TRANS ("Selected") + ": " + juce::String (view.getSelection().getLength() / rate, 3) + " s";
}

void SoundEditor::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (getStatus(), statusArea, juce::Justification::centredLeft);
}

int SoundEditor::layoutTools (int width, bool places)
{
    int x = 0;
    int y = 0;
    const auto place = [&] (juce::Component& button, int buttonWidth, int gap)
    {
        if (x > 0 && x + gap + buttonWidth > width)
        {
            x = 0;
            y += kButtonHeight + kGap;
        }
        x += x > 0 ? gap : 0;
        if (places)
        {
            button.setBounds (kMargin + x, kMargin + y, buttonWidth, kButtonHeight);
        }
        x += buttonWidth;
    };
    place (playButton, 36, 0);
    place (undoButton, undoButton.getBestWidthForHeight (kButtonHeight), kGroupGap);
    place (redoButton, redoButton.getBestWidthForHeight (kButtonHeight), kGap);
    for (size_t i = 0; i < tools.size(); ++i)
    {
        place (*tools[i].button, tools[i].button->getBestWidthForHeight (kButtonHeight), i == 0 || tools[i].startsGroup ? kGroupGap : kGap);
    }
    return y + kButtonHeight;
}

void SoundEditor::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    area.removeFromTop (layoutTools (area.getWidth(), true) + kMargin);
    juce::Rectangle<int> footer = area.removeFromBottom (kFooterHeight);
    area.removeFromBottom (6);
    juce::Rectangle<int> status = area.removeFromBottom (kStatusHeight + 4).withTrimmedTop (4);
    for (juce::Component* button : std::initializer_list<juce::Component*>{&fitButton, &largerButton, &smallerButton})
    {
        button->setBounds (status.removeFromRight (kStatusHeight + 4));
        status.removeFromRight (kGap);
    }
    statusArea = status;
    view.setBounds (area);

    if (applyButton.isVisible())
    {
        applyButton.setBounds (footer.removeFromRight (applyButton.getBestWidthForHeight (kFooterHeight) + 12));
        footer.removeFromRight (kGap * 2);
    }
    saveButton.setBounds (footer.removeFromRight (saveButton.getBestWidthForHeight (kFooterHeight)));
    footer.removeFromRight (kGap * 2);
    cancelButton.setBounds (footer.removeFromRight (cancelButton.getBestWidthForHeight (kFooterHeight)));
    othersButton.setBounds (footer.withTrimmedRight (kMargin));
}
} // namespace syntra
