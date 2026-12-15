#include "ui/InstrumentPanel.h"

#include "instruments/Sampler.h"
#include "instruments/Synth.h"
#include "ui/ProcessorEdit.h"

namespace syntra
{
namespace
{
    constexpr int kHeaderHeight = 34;
    constexpr int kKeyboardHeight = 54;
    constexpr int kCellWidth = 46;
    constexpr int kControlHeight = 64;
    constexpr int kTitleHeight = 20;
    constexpr int kSectionPadding = 6;
    constexpr int kSectionGap = 5;
    constexpr int kRefreshRate = 24;

    struct ControlSpec
    {
        const char* id;
        const char* label;
        const char* hint;
    };

    struct SectionSpec
    {
        juce::String title;
        std::vector<ControlSpec> controls;
        bool isEnvelope = false;
    };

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

    juce::Path createWavePath (const juce::String& name, juce::Rectangle<float> area)
    {
        constexpr int numPoints = 48;
        const std::array<float, 6> steps{0.3f, -0.7f, 0.9f, -0.2f, 0.5f, -0.9f};
        juce::Path path;
        for (int i = 0; i <= numPoints; ++i)
        {
            const float phase = static_cast<float> (i) / static_cast<float> (numPoints);
            float value = std::sin (phase * juce::MathConstants<float>::twoPi);
            if (name == "Saw")
            {
                value = i == numPoints ? -1.0f : 2.0f * phase - 1.0f;
            }
            if (name == "Square")
            {
                value = phase < 0.5f ? 1.0f : -1.0f;
            }
            if (name == "Triangle")
            {
                value = phase < 0.25f ? phase * 4.0f : (phase < 0.75f ? 2.0f - phase * 4.0f : phase * 4.0f - 4.0f);
            }
            if (name == "Random")
            {
                value = steps[static_cast<size_t> (juce::jmin (5, i * 6 / numPoints))];
            }

            const juce::Point<float> point (area.getX() + phase * area.getWidth(), area.getCentreY() - value * area.getHeight() * 0.5f);
            if (i == 0)
            {
                path.startNewSubPath (point);
            }
            else
            {
                path.lineTo (point);
            }
        }

        return path;
    }
} // namespace

class InstrumentPanel::Control : public juce::Component
{
public:
    Control (InstrumentPanel& p, const ControlSpec& spec, juce::RangedAudioParameter& parameter)
        : panel (p)
        , parameterId (parameter.getParameterID())
        , parameterName (juce::translate (parameter.getName (64)))
        , label (juce::translate (juce::String::fromUTF8 (spec.label)))
        , hint (juce::translate (juce::String::fromUTF8 (spec.hint)))
    {
        setComponentID (parameterId);
    }

    virtual void showValue (const juce::RangedAudioParameter& parameter) = 0;
    virtual int getNumCells() const { return 1; }
    virtual void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) = 0;

    void refresh()
    {
        const juce::RangedAudioParameter* parameter = findParameter();
        if (parameter != nullptr)
        {
            showValue (*parameter);
        }
    }

    const juce::String& getParameterId() const { return parameterId; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (11.0f));
        g.drawFittedText (label, getLocalBounds().removeFromBottom (15), juce::Justification::centred, 1, 0.75f);
    }

protected:
    juce::RangedAudioParameter* findParameter() const
    {
        BuiltinProcessor* processor = panel.getProcessor();
        return processor != nullptr ? processor->getParameterState().getParameter (parameterId) : nullptr;
    }

    void set (float normalised)
    {
        juce::RangedAudioParameter* parameter = findParameter();
        if (parameter != nullptr)
        {
            parameter->setValueNotifyingHost (normalised);
        }
    }

    void setOnce (float normalised)
    {
        panel.beginChange (parameterName);
        set (normalised);
        panel.commitChange();
    }

    juce::String getHint() const { return hint.isEmpty() ? parameterName : label + ": " + hint; }
    juce::Rectangle<int> getControlArea() const { return getLocalBounds().withTrimmedBottom (16); }

    InstrumentPanel& panel;
    juce::String parameterId;
    juce::String parameterName;
    juce::String label;
    juce::String hint;
};

class InstrumentPanel::KnobControl final : public Control
{
public:
    KnobControl (InstrumentPanel& p, const ControlSpec& spec, juce::RangedAudioParameter& parameter)
        : Control (p, spec, parameter), knob (p.context, getHint(), {0.0, 1.0}, static_cast<double> (parameter.getDefaultValue()))
    {
        knob.textFromValueFunction = [this] (double value)
        {
            const juce::RangedAudioParameter* current = findParameter();
            return current != nullptr ? formatParameter (*current, static_cast<float> (value)) : juce::String();
        };
        knob.setEditsImmediately (true);
        knob.onDragStart = [this]
        {
            dragging = true;
            panel.beginChange (parameterName);
        };
        knob.onDragEnd = [this]
        {
            dragging = false;
            panel.commitChange();
        };
        knob.onEdit = [this] (float value, juce::UndoManager*)
        {
            if (dragging)
            {
                set (value);
            }
            else
            {
                setOnce (value);
            }
        };
        addAndMakeVisible (knob);
    }

    void showValue (const juce::RangedAudioParameter& parameter) override { knob.showValue (static_cast<double> (parameter.getValue())); }
    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        targets.push_back (makeKeyTarget (owner, knob));
    }
    void resized() override { knob.setBounds (getControlArea().withSizeKeepingCentre (38, 38)); }

private:
    Knob knob;
    bool dragging = false;
};

class InstrumentPanel::WaveControl final : public Control, public juce::SettableTooltipClient
{
public:
    WaveControl (InstrumentPanel& p, const ControlSpec& spec, juce::AudioParameterChoice& parameter)
        : Control (p, spec, parameter), choices (parameter.choices)
    {
        setTooltip (getHint());
        setRepaintsOnMouseActivity (true);
    }

    int getNumCells() const override { return 2; }

    void showValue (const juce::RangedAudioParameter& parameter) override
    {
        const int index = juce::roundToInt (parameter.convertFrom0to1 (parameter.getValue()));
        if (std::exchange (selected, index) != index)
        {
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        Control::paint (g);
        for (int i = 0; i < choices.size(); ++i)
        {
            const juce::Rectangle<float> area = getButtonArea (i).toFloat();
            const bool hovered = area.contains (getMouseXYRelative().toFloat()) && isMouseOver();
            const juce::Colour accent = findColour (themeAccent);
            g.setColour (i == selected ? accent.withAlpha (0.22f) : findColour (themeControl).brighter (hovered ? 0.12f : 0.0f));
            g.fillRoundedRectangle (area, 3.0f);
            g.setColour (i == selected ? accent : findColour (themeTextDim));
            g.strokePath (createWavePath (choices[i], area.reduced (4.0f, 8.0f)), juce::PathStrokeType (1.5f));
        }
    }

    void mouseMove (const juce::MouseEvent&) override { repaint(); }

    void mouseDown (const juce::MouseEvent& event) override
    {
        for (int i = 0; i < choices.size(); ++i)
        {
            if (getButtonArea (i).contains (event.getPosition()))
            {
                choose (i);
            }
        }
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        for (int i = 0; i < choices.size(); ++i)
        {
            targets.push_back ({this, owner.getLocalArea (this, getButtonArea (i)), [this, i] { choose (i); }, {}, {}});
        }
    }

private:
    void choose (int index)
    {
        const juce::RangedAudioParameter* parameter = findParameter();
        if (parameter == nullptr)
            return;

        setOnce (parameter->convertTo0to1 (static_cast<float> (index)));
        refresh();
    }

    juce::Rectangle<int> getButtonArea (int index) const
    {
        const juce::Rectangle<int> area = getControlArea().reduced (3, 0).withSizeKeepingCentre (getWidth() - 6, 28);
        const int left = area.getWidth() * index / choices.size();
        const int right = area.getWidth() * (index + 1) / choices.size();
        return {area.getX() + left, area.getY(), right - left - 2, area.getHeight()};
    }

    juce::StringArray choices;
    int selected = -1;
};

class InstrumentPanel::ChoiceControl final : public Control
{
public:
    ChoiceControl (InstrumentPanel& p, const ControlSpec& spec, juce::AudioParameterChoice& parameter) : Control (p, spec, parameter)
    {
        int id = 1;
        for (const juce::String& choice : parameter.choices)
        {
            box.addItem (juce::translate (choice), id++);
        }
        box.setTooltip (getHint());
        box.setWantsKeyboardFocus (false);
        box.onChange = [this]
        {
            const juce::RangedAudioParameter* current = findParameter();
            if (current != nullptr && box.getSelectedItemIndex() >= 0)
            {
                setOnce (current->convertTo0to1 (static_cast<float> (box.getSelectedItemIndex())));
            }
        };
        addAndMakeVisible (box);
    }

    int getNumCells() const override { return 2; }

    void showValue (const juce::RangedAudioParameter& parameter) override
    {
        box.setSelectedItemIndex (juce::roundToInt (parameter.convertFrom0to1 (parameter.getValue())), juce::dontSendNotification);
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        targets.push_back (makeKeyTarget (owner, box));
    }
    void resized() override { box.setBounds (getControlArea().withSizeKeepingCentre (getWidth() - 6, 26)); }

private:
    juce::ComboBox box;
};

class InstrumentPanel::ToggleControl final : public Control
{
public:
    ToggleControl (InstrumentPanel& p, const ControlSpec& spec, juce::RangedAudioParameter& parameter)
        : Control (p, spec, parameter), button (getHint(), themeAccent)
    {
        button.onPress = [this] (bool)
        {
            const juce::RangedAudioParameter* current = findParameter();
            if (current != nullptr)
            {
                setOnce (current->getValue() > 0.5f ? 0.0f : 1.0f);
                refresh();
            }
        };
        addAndMakeVisible (button);
    }

    void showValue (const juce::RangedAudioParameter& parameter) override
    {
        button.setToggleState (parameter.getValue() > 0.5f, juce::dontSendNotification);
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets) override
    {
        targets.push_back (makeKeyTarget (owner, button));
    }
    void resized() override { button.setBounds (getControlArea().withSizeKeepingCentre (22, 22)); }

private:
    LedButton button;
};

class InstrumentPanel::EnvelopeView final : public juce::Component
{
public:
    void show (const std::array<float, 4>& newValues)
    {
        if (std::exchange (values, newValues) != newValues)
        {
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> frame = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (findColour (themeCanvas));
        g.fillRoundedRectangle (frame, 3.0f);

        const juce::Rectangle<float> area = frame.reduced (5.0f, 6.0f);
        const float stage = area.getWidth() / 4.0f;
        const float sustainY = area.getBottom() - values[2] * area.getHeight();
        const float attackX = area.getX() + values[0] * stage + 1.0f;
        const float decayX = attackX + values[1] * stage + 1.0f;
        const float holdX = decayX + stage * 0.8f;
        const float releaseX = holdX + values[3] * stage + 1.0f;

        juce::Path curve;
        curve.startNewSubPath (area.getX(), area.getBottom());
        curve.lineTo (attackX, area.getY());
        curve.quadraticTo (attackX + (decayX - attackX) * 0.25f, sustainY, decayX, sustainY);
        curve.lineTo (holdX, sustainY);
        curve.quadraticTo (holdX + (releaseX - holdX) * 0.25f, area.getBottom(), releaseX, area.getBottom());

        g.setColour (findColour (themeAccent).withAlpha (0.18f));
        g.fillPath (curve);
        g.setColour (findColour (themeAccent));
        g.strokePath (curve, juce::PathStrokeType (1.5f));
    }

private:
    std::array<float, 4> values{};
};

class InstrumentPanel::Section final : public juce::Component
{
public:
    Section (const juce::String& sectionTitle, bool showEnvelope) : title (sectionTitle)
    {
        if (showEnvelope)
        {
            envelope = std::make_unique<EnvelopeView>();
            addAndMakeVisible (*envelope);
        }
    }

    void add (std::unique_ptr<Control> control)
    {
        addAndMakeVisible (*control);
        controls.push_back (std::move (control));
    }

    void refresh (BuiltinProcessor& processor)
    {
        for (const std::unique_ptr<Control>& control : controls)
        {
            control->refresh();
        }
        if (envelope == nullptr || controls.size() != 4)
            return;

        std::array<float, 4> values{};
        for (size_t i = 0; i < values.size(); ++i)
        {
            const juce::RangedAudioParameter* parameter = processor.getParameterState().getParameter (controls[i]->getParameterId());
            values[i] = parameter != nullptr ? parameter->getValue() : 0.0f;
        }
        envelope->show (values);
    }

    int getPreferredWidth() const
    {
        int cells = envelope != nullptr ? 2 : 0;
        for (const std::unique_ptr<Control>& control : controls)
        {
            cells += control->getNumCells();
        }

        return cells * kCellWidth + kSectionPadding * 2;
    }

    int arrange (int width, bool apply)
    {
        const int available = width - kSectionPadding * 2;
        std::vector<std::pair<juce::Component*, int>> items;
        if (envelope != nullptr)
        {
            items.push_back ({envelope.get(), 2});
        }
        for (const std::unique_ptr<Control>& control : controls)
        {
            items.push_back ({control.get(), control->getNumCells()});
        }

        int y = kTitleHeight;
        for (size_t first = 0; first < items.size();)
        {
            size_t last = first;
            int cells = 0;
            while (last < items.size() && (last == first || (cells + items[last].second) * kCellWidth <= available))
            {
                cells += items[last].second;
                ++last;
            }

            int used = 0;
            for (size_t i = first; i < last && apply; ++i)
            {
                const int left = available * used / cells;
                used += items[i].second;
                const int right = available * used / cells;
                const int bottomSpace = items[i].first == envelope.get() ? 14 : 0;
                items[i].first->setBounds (kSectionPadding + left, y, right - left, kControlHeight - bottomSpace);
            }
            y += kControlHeight;
            first = last;
        }

        return y + kSectionPadding - 2;
    }

    void addKeyTargets (juce::Component& owner, std::vector<KeyTarget>& targets)
    {
        for (const std::unique_ptr<Control>& control : controls)
        {
            control->addKeyTargets (owner, targets);
        }
    }

    Control* find (const juce::String& parameterId) const
    {
        for (const std::unique_ptr<Control>& control : controls)
        {
            if (control->getParameterId() == parameterId)
                return control.get();
        }

        return nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> area = getLocalBounds().toFloat();
        g.setColour (findColour (themePanelHeader));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (title, getLocalBounds().removeFromTop (kTitleHeight).reduced (9, 0), juce::Justification::centredLeft);
    }

private:
    juce::String title;
    std::unique_ptr<EnvelopeView> envelope;
    std::vector<std::unique_ptr<Control>> controls;
};

InstrumentPanel::InstrumentPanel (UiContext& c)
    : ModelView (c)
    , previousPreset (Icon::Previous, TRANS ("Previous preset"))
    , nextPreset (Icon::Next, TRANS ("Next preset"))
    , keyboard (keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    viewport.setViewedComponent (&sectionContainer, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setWantsKeyboardFocus (false);
    presetBox.setWantsKeyboardFocus (false);
    presetBox.setTooltip (TRANS ("Ready-made sounds. Pick one and change it to your taste"));
    presetBox.addItemList (Synth::getPresetNames(), 1);
    presetBox.onChange = [this] { loadPreset (presetBox.getSelectedItemIndex()); };
    previousPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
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
        if (sectionContainer.isParentOf (target.component))
        {
            scrollIntoView (viewport, sectionContainer.getLocalArea (target.component, target.component->getLocalBounds()));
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
    const juce::String newType = channel.isValid() ? builtinTypeIdFrom (channel.getProcessorType()) : juce::String();
    if (newChannel != channelId || newType != typeId)
    {
        keyboardState.allNotesOff (0);
        channelId = newChannel;
        typeId = newType;
        showHeldNotes();
        rebuild();
    }
    repaint();
}

void InstrumentPanel::timerCallback()
{
    if (!isShowing())
        return;
    if (sections.empty() && getProcessor() != nullptr)
    {
        rebuild();
    }

    refresh();
}

void InstrumentPanel::rebuild()
{
    sections.clear();
    const bool isSynth = typeId == Synth::kTypeId;
    for (juce::Component* child : std::initializer_list<juce::Component*>{&presetBox, &previousPreset, &nextPreset})
    {
        child->setVisible (isSynth);
    }

    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr)
        return;

    std::vector<SectionSpec> specs = isSynth ? getSynthSections() : std::vector<SectionSpec>();
    if (typeId == Sampler::kTypeId)
    {
        specs = getSamplerSections();
    }
    std::vector<juce::String> names;
    names.reserve (static_cast<size_t> (processor->getParameters().size()) * 2);
    if (specs.empty())
    {
        SectionSpec generic{"Parameters", {}};
        for (juce::AudioProcessorParameter* parameter : processor->getParameters())
        {
            const juce::RangedAudioParameter* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
            if (ranged != nullptr)
            {
                names.push_back (ranged->getParameterID());
                const char* id = names.back().toRawUTF8();
                names.push_back (ranged->getName (64));
                generic.controls.push_back ({id, names.back().toRawUTF8(), ""});
            }
        }
        specs.push_back (std::move (generic));
    }

    for (const SectionSpec& spec : specs)
    {
        std::unique_ptr<Section> section = std::make_unique<Section> (juce::translate (spec.title), spec.isEnvelope);
        for (const ControlSpec& control : spec.controls)
        {
            juce::RangedAudioParameter* parameter = processor->getParameterState().getParameter (control.id);
            juce::AudioParameterChoice* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter);
            if (parameter == nullptr)
                continue;

            if (choice != nullptr && parameter->getParameterID().endsWith ("_wave"))
            {
                section->add (std::make_unique<WaveControl> (*this, control, *choice));
            }
            else if (choice != nullptr)
            {
                section->add (std::make_unique<ChoiceControl> (*this, control, *choice));
            }
            else if (dynamic_cast<juce::AudioParameterBool*> (parameter) != nullptr)
            {
                section->add (std::make_unique<ToggleControl> (*this, control, *parameter));
            }
            else
            {
                section->add (std::make_unique<KnobControl> (*this, control, *parameter));
            }
        }
        sectionContainer.addAndMakeVisible (*section);
        sections.push_back (std::move (section));
    }

    layoutSections();
    refresh();
}

void InstrumentPanel::refresh()
{
    BuiltinProcessor* processor = getProcessor();
    if (processor == nullptr)
        return;

    for (const std::unique_ptr<Section>& section : sections)
    {
        section->refresh (*processor);
    }

    const Synth* synth = dynamic_cast<const Synth*> (processor);
    if (synth != nullptr)
    {
        presetBox.setSelectedItemIndex (Synth::getPresetNames().indexOf (synth->getPresetName()), juce::dontSendNotification);
    }
}

void InstrumentPanel::loadPreset (int index)
{
    Synth* synth = dynamic_cast<Synth*> (getProcessor());
    if (synth == nullptr || index < 0)
        return;

    beginChange (TRANS ("Load preset"));
    synth->applyPreset (index);
    commitChange();
    refresh();
}

void InstrumentPanel::stepPreset (int offset)
{
    const int count = presetBox.getNumItems();
    loadPreset ((juce::jmax (0, presetBox.getSelectedItemIndex()) + offset + count) % count);
}

void InstrumentPanel::beginChange (const juce::String& editName)
{
    BuiltinProcessor* processor = getProcessor();
    stateBefore = processor != nullptr ? encodeProcessorState (*processor) : juce::String();
    context.beginEdit (editName);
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

std::vector<KeyTarget> InstrumentPanel::getKeyTargets()
{
    std::vector<KeyTarget> targets;
    if (presetBox.isVisible())
    {
        targets.push_back (makeKeyTarget (*this, presetBox));
        targets.push_back (makeKeyTarget (*this, previousPreset));
        targets.push_back (makeKeyTarget (*this, nextPreset));
    }
    for (const std::unique_ptr<Section>& section : sections)
    {
        section->addKeyTargets (*this, targets);
    }

    return targets;
}

bool InstrumentPanel::isKeyShown (int key) const { return keyboardState.isNoteOnForChannels (0xffff, key); }

juce::Component* InstrumentPanel::findControl (const juce::String& parameterId) const
{
    for (const std::unique_ptr<Section>& section : sections)
    {
        Control* control = section->find (parameterId);
        if (control != nullptr)
            return control;
    }

    return nullptr;
}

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

    const BuiltinInfo* info = findBuiltin (typeId);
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
    const int right = presetBox.isVisible() ? previousPreset.getX() - 6 : header.getRight();
    g.drawText (info != nullptr ? info->displayName : juce::String(), header.withRight (juce::jmax (header.getX(), right)),
                juce::Justification::centredLeft);
}

void InstrumentPanel::resized()
{
    juce::Rectangle<int> area = getLocalBounds();
    juce::Rectangle<int> header = area.removeFromTop (kHeaderHeight).reduced (8, 4);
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
    viewport.setBounds (area.reduced (kSectionGap, 0));
    layoutSections();
}

void InstrumentPanel::layoutSections()
{
    const int width = juce::jmax (kCellWidth * 3, viewport.getWidth() - viewport.getScrollBarThickness());
    int y = 0;
    for (size_t first = 0; first < sections.size();)
    {
        size_t last = first;
        int preferred = 0;
        while (last < sections.size() && (last == first || preferred + kSectionGap + sections[last]->getPreferredWidth() <= width))
        {
            preferred += sections[last]->getPreferredWidth() + (last > first ? kSectionGap : 0);
            ++last;
        }

        const int gaps = static_cast<int> (last - first - 1) * kSectionGap;
        const int content = juce::jmax (1, preferred - gaps);
        int used = 0;
        int height = 0;
        std::vector<juce::Rectangle<int>> areas;
        for (size_t i = first; i < last; ++i)
        {
            const int left = (width - gaps) * used / content;
            used += sections[i]->getPreferredWidth();
            const int right = (width - gaps) * used / content;
            areas.emplace_back (left + static_cast<int> (i - first) * kSectionGap, y, right - left, 0);
            height = juce::jmax (height, sections[i]->arrange (right - left, false));
        }
        for (size_t i = first; i < last; ++i)
        {
            sections[i]->setBounds (areas[i - first].withHeight (height));
            sections[i]->arrange (sections[i]->getWidth(), true);
        }
        y += height + kSectionGap;
        first = last;
    }

    sectionContainer.setSize (width, y);
}
} // namespace syntra
