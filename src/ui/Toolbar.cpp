#include "ui/Toolbar.h"

#include "ui/AudioInputs.h"
#include "ui/AutomationTargets.h"
#include "ui/ChannelActions.h"
#include "ui/NotesPanel.h"
#include "ui/TimeSignature.h"

namespace syntra
{
namespace
{
    constexpr int kButtonSize = 34;
    constexpr int kGap = 12;
    constexpr int kMenuButtonWidth = 18;
} // namespace

class ModeSwitch final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ModeSwitch (UiContext& c) : context (c) { setTooltip (TRANS ("Play the selected pattern or the whole song") + " (Ctrl+L)"); }

    void refresh()
    {
        const PlayMode current = context.engine.getTransportState().mode;
        if (current == mode)
            return;

        mode = current;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        juce::Rectangle<float> area = getLocalBounds().toFloat();
        g.setColour (findColour (themeCanvas));
        g.fillRoundedRectangle (area, 4.0f);
        const juce::Rectangle<float> top = area.removeFromTop (area.getHeight() * 0.5f);
        paintHalf (g, top, TRANS ("PATTERN"), mode == PlayMode::Pattern);
        paintHalf (g, area, TRANS ("SONG"), mode == PlayMode::Song);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        context.setPlayMode (event.y < getHeight() / 2 ? PlayMode::Pattern : PlayMode::Song);
        refresh();
    }

private:
    void paintHalf (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text, bool active) const
    {
        if (active)
        {
            g.setColour (findColour (themeAccent));
            g.fillRoundedRectangle (area.reduced (2.0f, 1.5f), 3.0f);
        }

        g.setColour (findColour (active ? themeAccentText : themeTextDim));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (text, area, juce::Justification::centred);
    }

    UiContext& context;
    PlayMode mode = PlayMode::Pattern;
};

Toolbar::Toolbar (UiContext& c)
    : ModelView (c)
    , modeSwitch (std::make_unique<ModeSwitch> (c))
    , playButton (Icon::Play, TRANS ("Play or pause"))
    , stopButton (Icon::Stop, TRANS ("Stop and return to the start"))
    , recordButton (Icon::Record, TRANS ("Record"))
    , recordMenuButton (Icon::Expand, TRANS ("Choose what to record"))
    , metronomeButton (Icon::Metronome, TRANS ("Metronome"))
    , tempo (c, TRANS ("Tempo"), {10.0, 999.0}, 0.1, 130.0, 1.0)
    , previousPattern (Icon::Previous, TRANS ("Previous pattern") + " (-)")
    , nextPattern (Icon::Next, TRANS ("Next pattern") + " (+)")
    , browserButton (Icon::Browser, TRANS ("Browser"))
    , playlistButton (Icon::Playlist, TRANS ("Playlist"))
    , rackButton (Icon::ChannelRack, TRANS ("Channel rack"))
    , pianoButton (Icon::PianoRoll, TRANS ("Piano roll"))
    , mixerButton (Icon::Mixer, TRANS ("Mixer"))
    , instrumentButton (Icon::Instrument, TRANS ("Instrument"))
    , masterVolume (c, TRANS ("Master volume"), {0.0, 1.0}, 0.8)
    , masterMeter (c, 0)
{
    setOpaque (true);
    playButton.setActiveColour (themeMeter);
    playButton.onClick = [this] { context.togglePause(); };
    stopButton.onClick = [this] { context.rewind(); };
    recordButton.setActiveColour (themeWarning);
    recordButton.onClick = [this] { context.toggleRecording(); };
    recordMenuButton.onClick = [this] { showRecordMenu (context, recordMenuButton, recordMenuButton.getLocalBounds()); };
    metronomeButton.onClick = [this] { context.recording.toggleMetronome(); };
    showShortcuts (false);

    tempo.setNumDecimalPlacesToDisplay (1);
    tempo.setDirectEntry (true);
    tempo.onEdit = [this] (float value, juce::UndoManager* undo) { context.project.setBpm (static_cast<double> (value), undo); };
    masterVolume.textFromValueFunction = formatFader;
    masterVolume.onEdit = [this] (float value, juce::UndoManager* undo)
    { context.project.setMasterVolume (value, canUndoVolume ? undo : nullptr); };

    attachTarget (context, tempo, [] { return juce::String ("tempo"); });
    attachTarget (context, masterVolume, [] { return juce::String ("master/volume"); });

    signatureButton.setWantsKeyboardFocus (false);
    signatureButton.setTooltip (TRANS ("Time signature: how many beats a bar has"));
    signatureButton.onClick = [this]
    {
        createTimeSignatureMenu (context).showMenuAsync (
            juce::PopupMenu::Options().withTargetComponent (signatureButton).withParentComponent (getTopLevelComponent()));
    };
    patternBox.setWantsKeyboardFocus (false);
    patternBox.setTooltip (TRANS ("Selected pattern"));
    patternBox.onChange = [this]
    {
        const std::vector<Pattern> patterns = getListedPatterns (context.project);
        const int index = patternBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow (index, static_cast<int> (patterns.size())))
        {
            context.selectPattern (patterns[static_cast<size_t> (index)].getId());
        }
    };
    previousPattern.onClick = [this] { stepPattern (-1); };
    nextPattern.onClick = [this] { stepPattern (1); };

    const std::vector<std::pair<IconButton*, PanelId>> panelButtons{
        {&browserButton, PanelId::Browser}, {&playlistButton, PanelId::Playlist}, {&rackButton, PanelId::ChannelRack},
        {&pianoButton, PanelId::PianoRoll}, {&mixerButton, PanelId::Mixer},       {&instrumentButton, PanelId::Instrument}};
    for (const std::pair<IconButton*, PanelId>& entry : panelButtons)
    {
        IconButton* button = entry.first;
        button->onClick = [this, id = entry.second] { juce::NullCheckedInvocation::invoke (onTogglePanel, id); };
        ToggleSweep::add (*button, "panels", [button] { return button->getToggleState(); }, button->onClick);
    }

    for (juce::Component* child : std::initializer_list<juce::Component*>{
             modeSwitch.get(), &playButton, &stopButton, &recordButton, &recordMenuButton, &metronomeButton, &tempo, &signatureButton,
             &patternBox, &previousPattern, &nextPattern, &browserButton, &playlistButton, &rackButton, &pianoButton, &mixerButton,
             &instrumentButton, &masterVolume, &masterMeter})
    {
        addAndMakeVisible (child);
    }

    modelChanged();
    timerCallback();
    startTimerHz (30);
}

Toolbar::~Toolbar() { stopTimer(); }

void Toolbar::setPanelState (PanelId id, bool open)
{
    switch (id)
    {
    case PanelId::ChannelRack:
        rackButton.setToggleState (open, juce::dontSendNotification);
        return;
    case PanelId::Playlist:
        playlistButton.setToggleState (open, juce::dontSendNotification);
        return;
    case PanelId::PianoRoll:
        pianoButton.setToggleState (open, juce::dontSendNotification);
        return;
    case PanelId::Mixer:
        mixerButton.setToggleState (open, juce::dontSendNotification);
        return;
    case PanelId::Browser:
        browserButton.setToggleState (open, juce::dontSendNotification);
        return;
    case PanelId::Instrument:
        instrumentButton.setToggleState (open, juce::dontSendNotification);
        return;
    }
}

void Toolbar::showShortcuts (bool spacePauses)
{
    const std::array<std::tuple<IconButton*, juce::String, Shortcut>, 7> buttons{
        {{&metronomeButton, TRANS ("Metronome"), Shortcut::Metronome},
         {&browserButton, TRANS ("Browser"), Shortcut::ShowBrowser},
         {&playlistButton, TRANS ("Playlist"), Shortcut::ShowPlaylist},
         {&rackButton, TRANS ("Channel rack"), Shortcut::ShowChannelRack},
         {&pianoButton, NotesPanel::getTitle (context.getSelectedPattern()), Shortcut::ShowPianoRoll},
         {&mixerButton, TRANS ("Mixer"), Shortcut::ShowMixer},
         {&instrumentButton, TRANS ("Instrument"), Shortcut::ShowInstrument}}};
    for (const auto& [button, title, shortcut] : buttons)
    {
        button->setTooltip (withShortcut (title, shortcut));
    }
    showRecordHint();

    const juce::String space = " (" + TRANS ("Space") + ")";
    const juce::String ctrlSpace = " (" + TRANS ("Ctrl+Space") + ")";
    playButton.setTooltip (TRANS ("Play or pause") + (spacePauses ? space : ctrlSpace) + "\n" +
                           TRANS ("Shift+R starts over while it is playing."));
    stopButton.setTooltip (TRANS ("Stop and return to the start") + (spacePauses ? ctrlSpace : space));
}

void Toolbar::setDefaultVolume (int decibels)
{
    masterVolume.setInitialValue (static_cast<double> (gainToFader (juce::Decibels::decibelsToGain (static_cast<float> (decibels)))));
}

juce::Rectangle<int> Toolbar::getArea (Section section) const
{
    switch (section)
    {
    case Section::Transport:
        return modeSwitch->getBounds().getUnion (stopButton.getBounds());
    case Section::PlayMode:
        return modeSwitch->getBounds();
    case Section::Tempo:
        return metronomeButton.getBounds().getUnion (signatureButton.getBounds());
    case Section::Patterns:
        return previousPattern.getBounds().getUnion (nextPattern.getBounds());
    case Section::Panels:
        return browserButton.getBounds().getUnion (instrumentButton.getBounds());
    case Section::Volume:
        return masterVolume.getBounds().getUnion (masterMeter.getBounds());
    }

    return {};
}

void Toolbar::togglePlayMode()
{
    const bool playsSong = context.engine.getTransportState().mode == PlayMode::Song;
    context.setPlayMode (playsSong ? PlayMode::Pattern : PlayMode::Song);
}

void Toolbar::paint (juce::Graphics& g)
{
    const juce::Colour base = findColour (themePanelHeader);
    g.setGradientFill (juce::ColourGradient::vertical (base.brighter (0.05f), 0.0f, base.darker (0.15f), static_cast<float> (getHeight())));
    g.fillAll();
    g.setColour (findColour (themeBackground));
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    g.setColour (findColour (themeCanvas));
    g.fillRoundedRectangle (positionArea.toFloat(), 4.0f);
    g.setColour (findColour (themeGridStrong));
    g.drawRoundedRectangle (positionArea.toFloat().reduced (0.5f), 4.0f, 1.0f);
    g.setColour (findColour (themeAccent));
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText (positionText, positionArea, juce::Justification::centred);

    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText ("BPM", tempoLabelArea, juce::Justification::centredLeft);
    juce::Rectangle<int> cpu = cpuArea;
    g.drawText ("CPU", cpu.removeFromTop (cpu.getHeight() / 2), juce::Justification::centredBottom);
    g.setColour (findColour (cpuPercent > 80 ? themeWarning : themeText));
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (juce::String (cpuPercent) + "%", cpu, juce::Justification::centredTop);
}

void Toolbar::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (10, 0);
    const auto place = [&area] (juce::Component& component, int width, int height)
    {
        component.setBounds (area.removeFromLeft (width).withSizeKeepingCentre (width, height));
        area.removeFromLeft (4);
    };

    place (*modeSwitch, 68, 38);
    place (playButton, kButtonSize, kButtonSize);
    place (stopButton, kButtonSize, kButtonSize);
    place (recordButton, kButtonSize, kButtonSize);
    place (recordMenuButton, kMenuButtonWidth, kButtonSize);
    place (metronomeButton, kButtonSize, kButtonSize);
    area.removeFromLeft (kGap);
    positionArea = area.removeFromLeft (124).withSizeKeepingCentre (124, kButtonSize);
    area.removeFromLeft (kGap);
    place (tempo, 62, 28);
    tempoLabelArea = area.removeFromLeft (28);
    place (signatureButton, 48, 28);
    area.removeFromLeft (kGap);
    place (previousPattern, 24, 28);
    place (patternBox, 150, 28);
    place (nextPattern, 24, 28);

    juce::Rectangle<int> right = getLocalBounds().reduced (10, 0);
    masterMeter.setBounds (right.removeFromRight (14).withSizeKeepingCentre (14, 40));
    right.removeFromRight (6);
    masterVolume.setBounds (right.removeFromRight (38).withSizeKeepingCentre (38, 38));
    right.removeFromRight (6);
    cpuArea = right.removeFromRight (36);
    right.removeFromRight (kGap);
    for (IconButton* button : {&instrumentButton, &mixerButton, &pianoButton, &rackButton, &playlistButton, &browserButton})
    {
        button->setBounds (right.removeFromRight (kButtonSize).withSizeKeepingCentre (kButtonSize, kButtonSize));
        right.removeFromRight (4);
    }
}

void Toolbar::modelChanged()
{
    const Pattern selected = context.getSelectedPattern();
    patternBox.clear (juce::dontSendNotification);
    patternBox.setTextWhenNothingSelected (selected.getName());
    int id = 1;
    for (const Pattern& pattern : getListedPatterns (context.project))
    {
        patternBox.addItem (pattern.getName().isEmpty() ? juce::String ("-") : pattern.getName(), id);
        if (pattern == selected)
        {
            patternBox.setSelectedId (id, juce::dontSendNotification);
        }
        ++id;
    }

    signatureButton.setButtonText (formatTimeSignature (context.project));
    const bool usesMicrophone = hasArmedInsert (context.project);
    recordButton.setIcon (usesMicrophone ? Icon::Microphone : Icon::Record);
    showRecordHint();
    valuesChanged();
}

void Toolbar::showRecordHint()
{
    const bool usesMicrophone = hasArmedInsert (context.project);
    recordButton.setTooltip (withShortcut (usesMicrophone ? TRANS ("Record the microphone") : TRANS ("Record notes"), Shortcut::Record));
}

bool Toolbar::showsValue (const juce::ValueTree&, const juce::Identifier& property) const
{
    return property == ids::bpm || property == ids::masterVolume;
}

void Toolbar::valuesChanged()
{
    const std::optional<float> automatedTempo = context.automation.getValue ("tempo");
    tempo.showValue (automatedTempo.has_value() ? automationToBpm (*automatedTempo) : context.project.getBpm());
    showAutomatedValue (context, masterVolume, "master/volume", context.project.getMasterVolume());
}

void Toolbar::automationMoved() { valuesChanged(); }

void Toolbar::timerCallback()
{
    const TransportState transport = context.engine.getTransportState();
    const bool running = transport.playing || context.recording.isCountingIn();
    playButton.setToggleState (running, juce::dontSendNotification);
    playButton.setIcon (running ? Icon::Pause : Icon::Play);
    recordButton.setToggleState (context.recording.isArmed(), juce::dontSendNotification);
    metronomeButton.setToggleState (context.recording.isMetronomeOn(), juce::dontSendNotification);
    modeSwitch->refresh();

    const Pattern pattern = context.getSelectedPattern();
    const bool wraps = transport.mode == PlayMode::Pattern && pattern.isValid();
    const juce::int64 tick = wraps ? transport.tick % pattern.getLengthTicks() : transport.tick;
    const juce::String position = formatPosition (tick, context.getBarTicks(), context.getBeatTicks());
    const int cpu = juce::roundToInt (context.engine.getCpuLoad() * 100.0f);
    if (position == positionText && cpu == cpuPercent)
        return;

    positionText = position;
    cpuPercent = cpu;
    repaint (positionArea);
    repaint (cpuArea);
}

void Toolbar::stepPattern (int direction)
{
    const std::vector<Pattern> patterns = getListedPatterns (context.project);
    const int index = patternBox.getSelectedItemIndex() + direction;
    if (juce::isPositiveAndBelow (index, static_cast<int> (patterns.size())))
    {
        context.selectPattern (patterns[static_cast<size_t> (index)].getId());
    }
}
} // namespace syntra
