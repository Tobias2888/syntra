#include "ui/InstrumentPanel.h"

#include "instruments/DrumSynth.h"
#include "instruments/SampledInstrument.h"
#include "instruments/Sampler.h"
#include "instruments/Synth.h"
#include "ui/InstrumentSounds.h"
#include "ui/PluginLibrary.h"
#include "ui/ProcessorEdit.h"
#include "ui/SoundReplacement.h"

namespace syntra
{
namespace
{
    constexpr int kHeaderHeight = 34;
    constexpr int kKeyboardHeight = 54;
    constexpr int kSectionGap = 5;
    constexpr int kRefreshRate = 24;
    constexpr int kPluginTextHeight = 36;
    constexpr int kOpenButtonWidth = 220;
    constexpr int kOpenButtonHeight = 34;
    constexpr int kMessageHeight = 100;

    std::vector<ControlSpec> createOscillatorSpecs (bool first)
    {
        return {{first ? "osc1_wave" : "osc2_wave", "Wave", "The basic character: saw is bright, square hollow, triangle soft, sine pure"},
                {first ? "osc1_level" : "osc2_level", "Level", "How loud this oscillator is"},
                {first ? "osc1_semi" : "osc2_semi", "Pitch", "Moves the pitch in semitones, 12 is one octave"},
                {first ? "osc1_fine" : "osc2_fine", "Fine", "Detunes slightly. Two oscillators a little apart sound fatter"},
                {first ? "osc1_width" : "osc2_width", "Width", "Only for the square wave: away from 50% sounds thinner and more nasal"}};
    }

    const std::vector<SectionSpec>& getSynthSections()
    {
        static const std::vector<SectionSpec> sections{
            {"Oscillator 1", createOscillatorSpecs (true)},
            {"Oscillator 2", createOscillatorSpecs (false)},
            {"Sub and noise",
             {{"sub_level", "Sub", "Adds a deep sine one octave below. Good for basses"},
              {"noise_level", "Noise", "Adds hiss, for wind, breath and sweeps"}}},
            {"Unison",
             {{"unison_voices", "Voices", "Plays several copies of the sound at once"},
              {"unison_detune", "Detune", "How far the copies are out of tune. More sounds wider and fatter"},
              {"unison_spread", "Spread", "Spreads the copies between left and right"}}},
            {"Filter",
             {{"filter_type", "Type", "Which part stays: low pass keeps the lows, high pass keeps the highs"},
              {"filter_cutoff", "Cutoff", "Where the filter starts. With low pass, lower sounds darker, higher sounds brighter"},
              {"filter_resonance", "Resonance", "Emphasises the sound around the cutoff, for a whistling or squelchy tone"},
              {"filter_env", "Envelope", "How strongly the filter envelope moves the cutoff on every note"},
              {"filter_key", "Key track", "Makes higher notes brighter"},
              {"filter_drive", "Drive", "Adds warm distortion"}}},
            {"Volume envelope",
             {{"amp_attack", "Attack", "How long a note takes to fade in"},
              {"amp_decay", "Decay", "How long it takes to fall to the sustain level"},
              {"amp_sustain", "Sustain", "How loud the note stays while you hold it"},
              {"amp_release", "Release", "How long the note rings after you let go"}},
             true},
            {"Filter envelope",
             {{"filter_attack", "Attack", "How long the filter takes to open"},
              {"filter_decay", "Decay", "How long it takes to fall to the sustain level"},
              {"filter_sustain", "Sustain", "How far the filter stays open while you hold the note"},
              {"filter_release", "Release", "How long the filter takes to close after you let go"}},
             true},
            {"LFO",
             {{"lfo_wave", "Wave", "The shape of the slow movement"},
              {"lfo_rate", "Rate", "How fast it moves"},
              {"lfo_pitch", "Pitch", "Moves the pitch up and down (vibrato)"},
              {"lfo_filter", "Filter", "Moves the filter up and down (wobble)"},
              {"lfo_volume", "Volume", "Moves the volume up and down (tremolo)"}}},
            {"Playing",
             {{"voice_mode", "Mode", "Poly plays chords, mono one note at a time, legato connects notes smoothly"},
              {"glide", "Glide", "Slides from one note to the next"},
              {"velocity", "Velocity", "How much the note velocity changes the volume"},
              {"gain", "Gain", "Overall loudness of this instrument"}}}};
        return sections;
    }

    const std::vector<SectionSpec>& getDrumSections()
    {
        static const std::vector<SectionSpec> sections{
            {"Sound",
             {{"pitch", "Pitch", "Moves the whole drum up or down in semitones"},
              {"length", "Length", "Makes the whole drum shorter or longer"},
              {"drive", "Drive", "Adds warm distortion"},
              {"gain", "Gain", "Overall loudness of this instrument"}}},
            {"Body",
             {{"body_level", "Level", "The tone of the drum, most important for kicks and toms"},
              {"body_pitch", "Pitch", "How deep the drum sounds"},
              {"body_decay", "Decay", "How long the tone rings"},
              {"body_overtone", "Overtone", "Adds a second, higher tone like a real drum skin"},
              {"sweep_amount", "Pitch drop", "How far the pitch falls at the start. This gives a kick its punch"},
              {"sweep_time", "Drop time", "How fast the pitch falls. Short is snappy, long sounds like a laser"},
              {"click_level", "Click", "A tiny tick at the start, so the drum cuts through"}}},
            {"Noise",
             {{"noise_level", "Level", "Adds hiss, for snares, claps and hats"},
              {"noise_filter", "Filter", "Which part of the hiss stays: lows, middle or highs"},
              {"noise_tone", "Tone", "Dark to bright"},
              {"noise_resonance", "Resonance", "Makes the hiss more tonal"},
              {"noise_decay", "Decay", "How long the hiss rings"},
              {"noise_width", "Width", "Spreads the hiss between left and right"},
              {"noise_bursts", "Claps", "Repeats the start quickly, like several hands clapping"},
              {"burst_spacing", "Spacing", "Time between the claps"}}},
            {"Metal",
             {{"metal_level", "Level", "A metallic ring, for hats, cymbals and cowbells"},
              {"metal_pitch", "Pitch", "How high the metal rings"},
              {"metal_tone", "Tone", "Removes the lows. Higher sounds thinner and brighter"},
              {"metal_decay", "Decay", "How long the metal rings. Short for closed hats, long for cymbals"},
              {"metal_ring", "Resonance", "Emphasises the edge of the tone"}}},
            {"Playing",
             {{"key_tracking", "Key track", "How much the played key changes the pitch"},
              {"overlap", "New hits", "Whether a new hit cuts off the previous one"},
              {"velocity", "Velocity", "How much the note velocity changes the volume"}}}};
        return sections;
    }

    const std::vector<SectionSpec>& getSampledSections()
    {
        static const std::vector<SectionSpec> sections{
            {"Sound",
             {{"gain", "Gain", "Overall loudness of this instrument"},
              {"pitch", "Pitch", "Moves the pitch in semitones, 12 is one octave"},
              {"tone", "Tone", "Turn it down for a darker, softer sound"},
              {"reverb", "Reverb", "How much the instrument sounds like it is played in a room"}}},
            {"Playing",
             {{"attack", "Fade in", "Lets notes start softly instead of right away"},
              {"release", "Ring out", "How long notes ring after you let go, compared to the real instrument"},
              {"vibrato", "Vibrato", "Lets the pitch of held notes wobble gently"},
              {"velocity", "Velocity", "How much the note velocity changes the volume"}}}};
        return sections;
    }

    const std::vector<SectionSpec>& getSamplerSections()
    {
        static const std::vector<SectionSpec> sections{{"Sound",
                                                        {{"gain", "Gain", "Overall loudness of this instrument"},
                                                         {"pitch", "Pitch", "Moves the pitch in semitones, 12 is one octave"},
                                                         {"start", "Start", "Skips the beginning of the sound"},
                                                         {"end", "End", "Cuts off the end of the sound"}}},
                                                       {"Playing",
                                                        {{"oneshot", "One shot", "Always plays the whole sound, however short the note is"},
                                                         {"loop", "Loop", "Repeats the sound while you hold the note"},
                                                         {"reverse", "Reverse", "Plays the sound backwards"}}},
                                                       {"Volume envelope",
                                                        {{"attack", "Attack", "How long a note takes to fade in"},
                                                         {"decay", "Decay", "How long it takes to fall to the sustain level"},
                                                         {"sustain", "Sustain", "How loud the note stays while you hold it"},
                                                         {"release", "Release", "How long the note rings after you let go"}},
                                                        true}};
        return sections;
    }

    void fillPresetBox (juce::ComboBox& box, const PresetInstrument& presets)
    {
        const juce::StringArray names = presets.listPresets();
        juce::PopupMenu group;
        for (int i = 0; i < names.size(); ++i)
        {
            const juce::String name = presets.getPresetGroup (i);
            if (name.isEmpty())
            {
                box.addItem (names[i], i + 1);
                continue;
            }

            group.addItem (i + 1, names[i]);
            if (i + 1 == names.size() || presets.getPresetGroup (i + 1) != name)
            {
                box.getRootMenu()->addSubMenu (name, std::exchange (group, {}));
            }
        }
    }

    std::vector<SectionSpec> getSections (const juce::String& type)
    {
        if (type == Synth::kTypeId)
            return getSynthSections();
        if (type == Sampler::kTypeId)
            return getSamplerSections();
        if (type == SampledInstrument::kTypeId)
            return getSampledSections();

        return type == DrumSynth::kTypeId ? getDrumSections() : std::vector<SectionSpec>();
    }
} // namespace

InstrumentPanel::InstrumentPanel (UiContext& c)
    : ModelView (c)
    , controls (c, *this)
    , playHelper (c)
    , previousPreset (Icon::Previous, TRANS ("Previous preset"))
    , nextPreset (Icon::Next, TRANS ("Next preset"))
    , ownPresets (
          c, *this,
          {[this] { return context.project.findChannel (channelId).getProcessorType(); },
           [this] { return context.project.findChannel (channelId).getName(); }, [this] { return captureProcessor (context, {channelId}); },
           [this] (const juce::XmlElement& preset)
           {
               applyProcessor (context, {channelId}, preset);
               refresh();
           },
           [this] { return getLocalBounds().removeFromTop (kHeaderHeight).reduced (8, 5).withTrimmedRight (28).removeFromRight (230); }})
    , helperButton (Icon::Wand, TRANS ("Play helper: turns single notes into chords, arpeggios or repeated notes and adds groove"))
    , soundButton (Icon::Slice, TRANS ("Edit sound: cut, silence, fade or remove noise"))
    , keyboard (keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setOpaque (true);
    content.addAndMakeVisible (controls);
    content.addAndMakeVisible (playHelper);
    viewport.setViewedComponent (&content, false);
    helperButton.onClick = [this] { playHelper.toggle(); };
    addAndMakeVisible (helperButton);
    soundButton.onClick = [this]
    {
        const SoundTarget target{SoundTarget::Kind::Channel, channelId};
        juce::NullCheckedInvocation::invoke (context.editSound, target);
    };
    addChildComponent (soundButton);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    presetBox.setWantsKeyboardFocus (false);
    presetBox.setTooltip (TRANS ("Ready-made sounds. Pick one and change it to your taste"));
    presetBox.onChange = [this] { loadPreset (presetBox.getSelectedItemIndex()); };
    previousPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    openButton.setButtonText (TRANS ("Open the plugin window"));
    openButton.setWantsKeyboardFocus (false);
    openButton.onClick = [this]
    {
        if (needsSounds)
        {
            downloadSounds();
            return;
        }

        juce::NullCheckedInvocation::invoke (context.openInstrument, channelId);
    };
    addChildComponent (openButton);
    keyboard.setWantsKeyboardFocus (false);
    keyboard.clearKeyMappings();
    keyboard.setAvailableRange (24, 108);
    keyboard.setLowestVisibleKey (36);
    keyboard.setOctaveForMiddleC (4);
    keyboard.setScrollButtonsVisible (false);
    keyboardState.addListener (this);
    context.addNoteListener (this);

    for (juce::Component* child : std::initializer_list<juce::Component*>{&viewport, &presetBox, &previousPreset, &nextPreset, &keyboard})
    {
        addAndMakeVisible (child);
    }

    cursor.onMoved = [this] (const KeyTarget& target)
    {
        if (content.isParentOf (target.component))
        {
            scrollIntoView (viewport, content.getLocalArea (target.component, target.component->getLocalBounds()));
        }
    };

    lookAndFeelChanged();
    modelChanged();
    startTimerHz (kRefreshRate);
}

InstrumentPanel::~InstrumentPanel()
{
    context.removeNoteListener (this);
    keyboardState.removeListener (this);
    stopTimer();
}

BuiltinProcessor* InstrumentPanel::getProcessor() const
{
    BuiltinProcessor* processor = dynamic_cast<BuiltinProcessor*> (context.engine.getChannelProcessor (channelId));
    return processor != nullptr && processor->getTypeId() == typeId ? processor : nullptr;
}

void InstrumentPanel::lookAndFeelChanged()
{
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffd8dde2));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff22272c));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff8b949c));
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, findColour (themeAccent).withAlpha (0.7f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, findColour (themeAccent).withAlpha (0.25f));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
}

void InstrumentPanel::modelChanged()
{
    const Channel channel = context.getSelectedChannel();
    const juce::String newChannel = channel.isValid() ? channel.getId() : juce::String();
    const juce::String fullType = channel.isValid() ? channel.getProcessorType() : juce::String();
    const juce::String newType = isPluginType (fullType) ? fullType : builtinTypeIdFrom (fullType);
    if (newChannel != channelId || newType != typeId)
    {
        keyboardState.allNotesOff (0);
        channelId = newChannel;
        typeId = newType;
        showHeldNotes();
        playHelper.setChannel (channelId);
        rebuild();
    }
    helperButton.setVisible (channel.isValid());
    const bool hadSoundButton = soundButton.isVisible();
    soundButton.setVisible (channel.isValid() && hasEditableSound (channel));
    helperButton.setToggleState (playHelper.isActive(), juce::dontSendNotification);
    if (playHelper.refresh() || soundButton.isVisible() != hadSoundButton)
    {
        resized();
    }
    repaint();
}

void InstrumentPanel::timerCallback()
{
    if (!isShowing())
        return;
    if (controls.isEmpty() && getProcessor() != nullptr)
    {
        rebuild();
    }
    ownPresets.getButton().setVisible (context.engine.getChannelProcessor (channelId) != nullptr);

    if (playHelper.refresh())
    {
        resized();
    }
    refresh();
}

void InstrumentPanel::rebuild()
{
    controls.clear();
    showMissingSounds();
    const PresetInstrument* presets = dynamic_cast<const PresetInstrument*> (getProcessor());
    presetBox.clear (juce::dontSendNotification);
    if (presets != nullptr)
    {
        fillPresetBox (presetBox, *presets);
    }
    for (juce::Component* child : std::initializer_list<juce::Component*>{&presetBox, &previousPreset, &nextPreset})
    {
        child->setVisible (presets != nullptr);
    }
    ownPresets.getButton().setVisible (context.engine.getChannelProcessor (channelId) != nullptr);

    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr)
        return;

    std::vector<SectionSpec> specs = getSections (typeId);
    if (specs.empty())
    {
        specs = createGenericSections (*processor);
    }

    controls.build (*processor, specs);
    layoutSections();
    refresh();
}

void InstrumentPanel::refresh()
{
    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr)
        return;

    showMissingSounds();
    controls.refresh();

    const PresetInstrument* presets = dynamic_cast<const PresetInstrument*> (processor);
    if (presets != nullptr)
    {
        presetBox.setSelectedItemIndex (presets->listPresets().indexOf (presets->getPresetName()), juce::dontSendNotification);
    }
}

void InstrumentPanel::showMissingSounds()
{
    const SampledInstrument* instrument = dynamic_cast<const SampledInstrument*> (getProcessor());
    const bool wasNeeded = std::exchange (needsSounds, instrument != nullptr && !instrument->isLoaded());
    openButton.setVisible (showsPlugin() || needsSounds);
    openButton.setButtonText (needsSounds ? getSoundsStatus() : TRANS ("Open the plugin window"));
    viewport.setVisible (!needsSounds || playHelper.isActive());
    if (wasNeeded != needsSounds)
    {
        repaint();
    }
}

void InstrumentPanel::loadPreset (int index)
{
    PresetInstrument* presets = dynamic_cast<PresetInstrument*> (getProcessor());
    if (presets == nullptr || index < 0)
        return;

    beginChange (TRANS ("Load preset"), false);
    presets->applyPreset (index);
    commitChange();
    refresh();
}

void InstrumentPanel::stepPreset (int offset)
{
    const int count = presetBox.getNumItems();
    loadPreset ((juce::jmax (0, presetBox.getSelectedItemIndex()) + offset + count) % count);
}

void InstrumentPanel::beginChange (const juce::String& editName, bool continuesEdit)
{
    BuiltinProcessor* processor = getProcessor();
    stateBefore = processor != nullptr ? encodeProcessorState (*processor) : juce::String();
    if (!continuesEdit)
    {
        context.beginEdit (editName);
    }
}

void InstrumentPanel::commitChange()
{
    BuiltinProcessor* processor = getProcessor();
    const juce::String before = std::exchange (stateBefore, {});
    if (processor != nullptr && before.isNotEmpty())
    {
        changeProcessorState (context, channelId, before, encodeProcessorState (*processor), context.continueEdit());
    }
}

bool InstrumentPanel::showsPlugin() const { return isPluginType (typeId); }

void InstrumentPanel::paintPlugin (juce::Graphics& g, const Channel& channel)
{
    const bool isMissing = needsSounds || context.engine.getChannelProcessor (channel.getId()) == nullptr;
    const juce::String missingText = needsSounds ? TRANS ("This instrument still needs its recorded sounds.")
                                                 : TRANS ("Plugin not found. Its settings stay in the song.");
    const juce::Rectangle<int> area = openButton.getBounds().translated (0, -kPluginTextHeight - 8).withHeight (kPluginTextHeight);
    g.setColour (findColour (isMissing ? themeWarning : themeTextDim));
    g.setFont (juce::FontOptions (13.0f));
    g.drawFittedText (isMissing ? missingText : TRANS ("This plugin has its own window."),
                      area.withSizeKeepingCentre (getWidth() - 20, kPluginTextHeight), juce::Justification::centredBottom, 2);
}

std::vector<KeyTarget> InstrumentPanel::getKeyTargets()
{
    std::vector<KeyTarget> targets;
    if (openButton.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, openButton));
    }
    if (presetBox.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, presetBox));
        targets.push_back (makeKeyTarget (*this, previousPreset));
        targets.push_back (makeKeyTarget (*this, nextPreset));
    }
    if (ownPresets.getButton().isVisible())
    {
        targets.push_back (makeKeyTarget (*this, ownPresets.getButton()));
    }
    if (helperButton.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, helperButton));
    }
    if (soundButton.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, soundButton));
    }
    controls.addKeyTargets (*this, targets);
    playHelper.addKeyTargets (*this, targets);

    return targets;
}

bool InstrumentPanel::isKeyShown (int key) const { return keyboardState.isNoteOnForChannels (0xffff, key); }

void InstrumentPanel::handleNoteOn (juce::MidiKeyboardState*, int, int key, float velocity)
{
    if (mirroring)
        return;

    playingChannel = channelId;
    playingKeys.insert (key);
    context.performNote (playingChannel, key, juce::jmax (0.3f, velocity), true);
}

void InstrumentPanel::handleNoteOff (juce::MidiKeyboardState*, int, int key, float)
{
    if (playingKeys.erase (key) > 0)
    {
        context.performNote (playingChannel, key, 0.0f, false);
    }
}

void InstrumentPanel::noteChanged (const juce::String& noteChannel, int key, bool isDown)
{
    if (noteChannel != channelId || playingKeys.count (key) > 0)
        return;

    const juce::ScopedValueSetter<bool> scope (mirroring, true);
    if (isDown)
    {
        keyboardState.noteOn (1, key, 1.0f);
    }
    else
    {
        keyboardState.noteOff (1, key, 0.0f);
    }
}

void InstrumentPanel::showHeldNotes()
{
    for (int key = 0; key < 128; ++key)
    {
        if (context.isNoteDown (channelId, key))
        {
            noteChanged (channelId, key, true);
        }
    }
}

void InstrumentPanel::paint (juce::Graphics& g)
{
    g.fillAll (findColour (themePanel));
    const Channel channel = context.project.findChannel (channelId);
    juce::Rectangle<int> header = getLocalBounds().removeFromTop (kHeaderHeight).reduced (10, 0);
    if (!channel.isValid())
    {
        drawEmptyHint (g, getLocalBounds(), TRANS ("Select a channel to see its instrument"), findColour (themeTextDim));
        return;
    }

    if (showsPlugin() || needsSounds)
    {
        paintPlugin (g, channel);
    }
    g.setColour (channel.getColourValue());
    g.fillRoundedRectangle (header.removeFromLeft (4).withSizeKeepingCentre (4, 16).toFloat(), 2.0f);
    header.removeFromLeft (8);
    const juce::Font font (juce::FontOptions (14.0f, juce::Font::bold));
    const int nameWidth = juce::jmin (header.getWidth() / 3, juce::GlyphArrangement::getStringWidthInt (font, channel.getName()) + 10);
    g.setFont (font);
    g.setColour (findColour (themeText));
    g.drawText (channel.getName(), header.removeFromLeft (nameWidth), juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (findColour (themeTextDim));
    const int right = presetBox.isVisible() ? previousPreset.getX() - 6 : (soundButton.isVisible() ? soundButton : helperButton).getX() - 6;
    g.drawText (getProcessorName (channel.getProcessorType()), header.withRight (juce::jmax (header.getX(), right)),
                juce::Justification::centredLeft);
}

void InstrumentPanel::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kHeaderHeight).reduced (8, 4);
    ownPresets.getButton().setBounds (header.removeFromRight (24));
    header.removeFromRight (3);
    helperButton.setBounds (header.removeFromRight (24));
    header.removeFromRight (3);
    if (soundButton.isVisible())
    {
        soundButton.setBounds (header.removeFromRight (24));
        header.removeFromRight (3);
    }
    nextPreset.setBounds (header.removeFromRight (24));
    header.removeFromRight (3);
    presetBox.setBounds (header.removeFromRight (juce::jmin (170, header.getWidth() / 2)));
    header.removeFromRight (3);
    previousPreset.setBounds (header.removeFromRight (24));

    keyboard.setVisible (area.getHeight() > kKeyboardHeight * 3);
    if (keyboard.isVisible())
    {
        keyboard.setBounds (area.removeFromBottom (kKeyboardHeight));
        keyboard.setKeyWidth (juce::jmax (14.0f, static_cast<float> (getWidth()) / 50.0f));
    }
    const bool hasMessage = showsPlugin() || needsSounds;
    juce::Rectangle<int> messageArea = area;
    if (hasMessage && playHelper.isActive())
    {
        messageArea = area.removeFromTop (kMessageHeight);
    }
    viewport.setBounds (area.reduced (kSectionGap, 0));
    openButton.setBounds (messageArea.withSizeKeepingCentre (kOpenButtonWidth, kOpenButtonHeight).translated (0, kPluginTextHeight / 2));
    layoutSections();
}

void InstrumentPanel::layoutSections()
{
    const int width = viewport.getWidth() - viewport.getScrollBarThickness();
    const bool hasControls = !controls.isEmpty() && !needsSounds;
    controls.setVisible (hasControls);
    const int height = hasControls ? controls.arrange (width) : 0;
    playHelper.setTopLeftPosition (0, height);
    content.setSize (width, height + playHelper.arrange (width));
}
} // namespace syntra
