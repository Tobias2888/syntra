#include "ui/ClipProperties.h"

#include <cmath>

namespace syntra
{
namespace
{
    constexpr int kWidth = 320;
    constexpr int kHeight = 212;
    constexpr int kPatternHeight = 248;
    constexpr int kMargin = 12;
    constexpr int kKnobSize = 46;
    constexpr int kLabelWidth = 84;
    constexpr int kRowHeight = 26;
    constexpr int kTitleHeight = 24;
    constexpr int kPatternTitleHeight = PatternHeader::kHeight + 12;
    constexpr int kCaptionHeight = 32;
    constexpr double kPitchRange = 24.0;
    constexpr double kQuietest = -48.0;
    constexpr double kLoudest = 12.0;
    constexpr std::array<double, 17> kLengthSteps{0.1, 0.125, 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.25,
                                                  1.5, 2.0,   3.0,  4.0,       5.0, 6.0,       8.0,  10.0};

    class PitchKnob final : public ParameterSlider
    {
    public:
        explicit PitchKnob (UiContext& c)
            : ParameterSlider (c, TRANS ("Pitch"), RotaryHorizontalVerticalDrag, {-kPitchRange, kPitchRange}, 0.0)
        {
            textFromValueFunction = [] (double value) { return (value > 0.004 ? "+" : "") + juce::String (value, 2) + " st"; };
        }

    private:
        double getSnappedValue (double exactValue) override { return std::round (exactValue); }

        double getScrolledValue (float notches, const juce::ModifierKeys& mods) override
        {
            const double value = getValue() + static_cast<double> (notches) * (mods.isShiftDown() ? 0.05 : 1.0);
            return juce::jlimit (-kPitchRange, kPitchRange, mods.isCommandDown() ? std::round (value) : value);
        }
    };

    class LengthKnob final : public ParameterSlider
    {
    public:
        LengthKnob (UiContext& c, const juce::String& name)
            : ParameterSlider (c, name, RotaryHorizontalVerticalDrag, {1.0 / kMaxClipSpeed, 1.0 / kMinClipSpeed}, 1.0)
        {
            setNormalisableRange ({1.0 / kMaxClipSpeed, 1.0 / kMinClipSpeed, [] (double start, double end, double proportion)
                                   { return start * std::pow (end / start, proportion); }, [] (double start, double end, double value)
                                   { return std::log (value / start) / std::log (end / start); }});
            setValue (1.0, juce::dontSendNotification);
            textFromValueFunction = [] (double value) { return juce::String (value * 100.0, 1) + " %"; };
        }

    private:
        double getSnappedValue (double exactValue) override
        {
            return *std::min_element (kLengthSteps.begin(), kLengthSteps.end(), [exactValue] (double a, double b)
                                      { return std::abs (std::log (a / exactValue)) < std::abs (std::log (b / exactValue)); });
        }
    };
} // namespace

ClipProperties::ClipProperties (UiContext& c, const Clip& newClip)
    : ModelView (c)
    , clip (newClip)
    , isPattern (isPatternClip (newClip))
    , seconds (getSoundSeconds (juce::File (c.project.findAudioFile (newClip.getRefId()).getPath())))
    , pitch (std::make_unique<PitchKnob> (c))
    , length (std::make_unique<LengthKnob> (c, TRANS ("Length")))
    , time (std::make_unique<LengthKnob> (c, TRANS ("Time")))
    , volume (std::make_unique<Knob> (c, TRANS ("Volume"), juce::Range<double> (kQuietest, kLoudest), 0.0))
    , header (c)
    , uniqueButton (TRANS ("Make unique"))
    , editButton (TRANS ("Edit sound") + "...")
{
    pitch->onEdit = [this] (float value, juce::UndoManager* undo) { setClipPitch (clip, isPattern ? std::round (value) : value, undo); };
    volume->onEdit = [this] (float value, juce::UndoManager* undo)
    { clip.setGainDb (value <= static_cast<float> (kQuietest) ? -100.0f : value, undo); };
    volume->textFromValueFunction = [] (double value) { return formatFader (value); };
    time->textFromValueFunction = [this] (double value)
    {
        return formatLength (std::llround (static_cast<double> (getSoundTicks()) * value), context.getBeatTicks()) + "  (" +
               juce::String (static_cast<double> (getSoundTicks()) * value * 60.0 / (context.project.getBpm() * kPpq), 2) + " s)";
    };
    time->setHint (TRANS ("Can be fitted to beats or a tempo."));
    time->onMenu = [this] { showTimeMenu(); };
    for (ParameterSlider* knob : {length.get(), time.get()})
    {
        knob->onEdit = [this] (float value, juce::UndoManager* undo) { speed.set (clip, 1.0 / static_cast<double> (value), undo); };
    }
    for (ParameterSlider* knob : {pitch.get(), length.get(), time.get(), volume.get()})
    {
        knob->setPopupDisplayEnabled (true, false, nullptr);
        addAndMakeVisible (*knob);
    }

    for (const StretchMode& mode : getStretchModes (isPattern))
    {
        modeBox.addItem (TRANS (mode.name), modeBox.getNumItems() + 1);
    }
    modeBox.onChange = [this]
    {
        const StretchMode& mode = getStretchModes (isPattern)[static_cast<size_t> (juce::jmax (0, modeBox.getSelectedItemIndex()))];
        if (getShownStretchMode (clip) != mode.id)
        {
            setClipStretchMode (clip, mode.id, context.beginEdit (TRANS ("Stretch mode")));
        }
    };
    insertBox.onChange = [this]
    {
        const int insert = juce::jmax (0, insertBox.getSelectedItemIndex());
        if (clip.getMixerInsert() != insert)
        {
            clip.setMixerInsert (insert, context.beginEdit (TRANS ("Route clip")));
        }
    };
    for (juce::ComboBox* box : {&modeBox, &insertBox})
    {
        box->setWantsKeyboardFocus (false);
        addAndMakeVisible (*box);
    }
    insertBox.setVisible (!isPattern);
    header.onClose = [this] { juce::NullCheckedInvocation::invoke (onClose); };
    uniqueButton.setTooltip (TRANS ("Gives this clip its own copy of the pattern, so that changes no longer affect the other clips"));
    uniqueButton.setWantsKeyboardFocus (false);
    uniqueButton.onClick = [this] { makeClipsUnique (context, {clip}); };
    editButton.setTooltip (TRANS ("Cut, silence, fade or remove noise"));
    editButton.setWantsKeyboardFocus (false);
    editButton.onClick = [this]
    {
        UiContext& target = context;
        const SoundTarget sound{SoundTarget::Kind::Clip, clip.getId()};
        juce::NullCheckedInvocation::invoke (onClose);
        juce::MessageManager::callAsync (
            [shown = juce::WeakReference<UiContext> (&target), sound]
            {
                if (shown != nullptr)
                {
                    juce::NullCheckedInvocation::invoke (shown->editSound, sound);
                }
            });
    };
    addChildComponent (editButton);
    editButton.setVisible (!isPattern);
    addChildComponent (header);
    addChildComponent (uniqueButton);
    header.setVisible (isPattern);
    uniqueButton.setVisible (isPattern);

    setSize (kWidth, isPattern ? kPatternHeight : kHeight);
    modelChanged();
}

ClipProperties::~ClipProperties() = default;

juce::int64 ClipProperties::getSoundTicks() const
{
    const Pattern pattern = isPattern ? context.project.findPattern (clip.getRefId()) : Pattern();
    return pattern.isValid() ? pattern.getLengthTicks() : secondsToTicks (seconds, context.project.getBpm());
}

juce::String ClipProperties::getTitle() const { return context.project.findAudioFile (clip.getRefId()).getName(); }

std::array<ParameterSlider*, 4> ClipProperties::getKnobs() const { return {pitch.get(), length.get(), time.get(), volume.get()}; }

void ClipProperties::modelChanged()
{
    if (!clip.getTree().getParent().isValid())
    {
        juce::NullCheckedInvocation::invoke (onClose);
        return;
    }
    if (isPattern)
    {
        header.setPattern (context.project.findPattern (clip.getRefId()));
        uniqueButton.setEnabled (canMakeUnique (context, {clip}));
    }

    const juce::String mode = getShownStretchMode (clip);
    const double currentSpeed = clip.getStretchMode() == "none" && !isPattern ? 1.0 : clip.getSpeed();
    pitch->showValue (static_cast<double> (mode == "resample" ? 0.0f : clip.getPitchSemis()));
    length->showValue (1.0 / currentSpeed);
    time->showValue (1.0 / currentSpeed);
    volume->showValue (juce::jmax (kQuietest, static_cast<double> (clip.getGainDb())));
    for (size_t i = 0; i < getStretchModes (isPattern).size(); ++i)
    {
        if (mode == getStretchModes (isPattern)[i].id)
        {
            modeBox.setSelectedItemIndex (static_cast<int> (i), juce::dontSendNotification);
            description = TRANS (getStretchModes (isPattern)[i].description);
        }
    }

    insertBox.clear (juce::dontSendNotification);
    for (const MixerInsert& insert : context.project.getInserts())
    {
        insertBox.addItem (insert.getName(), insertBox.getNumItems() + 1);
    }
    insertBox.setSelectedItemIndex (clip.getMixerInsert(), juce::dontSendNotification);
    repaint();
}

void ClipProperties::showTimeMenu()
{
    const juce::Component::SafePointer<ClipProperties> safe (this);
    const auto setTicks = [safe] (juce::int64 ticks)
    {
        if (safe != nullptr && ticks > 0)
        {
            safe->speed.set (safe->clip, static_cast<double> (safe->getSoundTicks()) / static_cast<double> (ticks),
                             safe->context.beginEdit (TRANS ("Change length")));
        }
    };

    juce::PopupMenu menu;
    menu.addItem (TRANS ("Original length"), [setTicks, ticks = getSoundTicks()] { setTicks (ticks); });
    menu.addSeparator();
    const juce::int64 beat = context.getBeatTicks();
    const juce::int64 bar = context.getBarTicks();
    for (const int beats : {1, 2})
    {
        menu.addItem (juce::String (beats) + " " + (beats == 1 ? TRANS ("beat") : TRANS ("beats")),
                      [setTicks, ticks = beats * beat] { setTicks (ticks); });
    }
    for (const int bars : {1, 2, 4, 8, 16})
    {
        menu.addItem (juce::String (bars) + " " + (bars == 1 ? TRANS ("bar") : TRANS ("bars")),
                      [setTicks, ticks = bars * bar] { setTicks (ticks); });
    }

    if (!isPattern)
    {
        juce::PopupMenu tempos;
        addTempoItems (tempos, context, clip, seconds);
        menu.addSeparator();
        menu.addSubMenu (TRANS ("Fit to tempo"), tempos);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (time.get()));
}

void ClipProperties::paint (juce::Graphics& g)
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    if (!isPattern)
    {
        g.drawText (getTitle(), area.removeFromTop (kTitleHeight).withRight (editButton.getX() - 6), juce::Justification::topLeft);
    }

    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    const std::array<juce::String, 4> names{TRANS ("Pitch"), TRANS ("Length"), TRANS ("Time"), TRANS ("Volume")};
    const std::array<ParameterSlider*, 4> knobs = getKnobs();
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        g.drawText (names[i], knobs[i]->getBounds().expanded (14, 0).withY (knobs[i]->getBottom()).withHeight (16),
                    juce::Justification::centred);
    }
    g.drawText (TRANS ("Mode"), kMargin, modeBox.getY(), kLabelWidth, modeBox.getHeight(), juce::Justification::centredLeft);
    if (!isPattern)
    {
        g.drawText (TRANS ("Mixer track"), kMargin, insertBox.getY(), kLabelWidth, insertBox.getHeight(), juce::Justification::centredLeft);
    }
    g.drawFittedText (description, modeBox.getX(), modeBox.getBottom() + 3, modeBox.getWidth(), kCaptionHeight,
                      juce::Justification::topLeft, 2);
}

void ClipProperties::resized()
{
    const int editWidth = editButton.getBestWidthForHeight (kTitleHeight - 2);
    editButton.setBounds (getLocalBounds().reduced (kMargin).removeFromTop (kTitleHeight - 2).removeFromRight (editWidth));
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).withTrimmedTop (isPattern ? kPatternTitleHeight : kTitleHeight);
    juce::Rectangle<int> knobs = area.removeFromTop (kKnobSize);
    header.setBounds (getLocalBounds().reduced (kMargin).withHeight (PatternHeader::kHeight));
    const std::array<ParameterSlider*, 4> shown = getKnobs();
    const int cell = knobs.getWidth() / static_cast<int> (shown.size());
    for (ParameterSlider* knob : shown)
    {
        knob->setBounds (knobs.removeFromLeft (cell).withSizeKeepingCentre (kKnobSize, kKnobSize));
    }

    area.removeFromTop (28);
    modeBox.setBounds (area.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth));
    area.removeFromTop (kCaptionHeight + 8);
    const juce::Rectangle<int> lastRow = area.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth);
    insertBox.setBounds (lastRow);
    uniqueButton.setBounds (lastRow);
}
} // namespace syntra
