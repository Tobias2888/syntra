#include "ui/VelocityLfo.h"

#include <cmath>
#include <utility>

namespace syntra
{
namespace
{
    constexpr int kWidth = 264;
    constexpr int kHeight = 372;
    constexpr int kMargin = 12;
    constexpr int kTitleHeight = 24;
    constexpr int kColumnHeight = 26;
    constexpr int kKnobRow = 48;
    constexpr int kKnobSize = 40;
    constexpr int kCurveHeight = 44;
    constexpr size_t kPhaseIndex = 6;
    constexpr double kSlowest = 0.125;
    constexpr double kFastest = 16.0;

    class SpeedKnob final : public ParameterSlider
    {
    public:
        explicit SpeedKnob (UiContext& c) : ParameterSlider (c, TRANS ("Speed"), RotaryHorizontalVerticalDrag, {kSlowest, kFastest}, 1.0)
        {
            setNormalisableRange ({kSlowest, kFastest, [] (double start, double end, double proportion)
                                   { return start * std::pow (end / start, proportion); }, [] (double start, double end, double value)
                                   { return std::log (value / start) / std::log (end / start); }});
            setValue (1.0, juce::dontSendNotification);
            textFromValueFunction = [] (double value) { return juce::String (value, 2) + " " + TRANS ("waves per bar"); };
        }

    private:
        double getSnappedValue (double exactValue) override { return std::exp2 (std::round (std::log2 (exactValue))); }
    };

    double getWave (LfoSettings::Shape shape, double cycles)
    {
        const double position = cycles - std::floor (cycles);
        switch (shape)
        {
        case LfoSettings::Shape::Sine:
            return std::sin (position * juce::MathConstants<double>::twoPi);
        case LfoSettings::Shape::Triangle:
            return position < 0.25 ? position * 4.0 : (position < 0.75 ? 2.0 - position * 4.0 : position * 4.0 - 4.0);
        case LfoSettings::Shape::Square:
            return position < 0.5 ? 1.0 : -1.0;
        case LfoSettings::Shape::Saw:
            return 1.0 - position * 2.0;
        }

        return 0.0;
    }
} // namespace

double LfoSettings::getValue (double position, double numBars) const
{
    const LfoPoint& last = usesEnd ? end : start;
    const double value = start.value + (last.value - start.value) * position;
    const double range = start.range + (last.range - start.range) * position;
    const double cycles = numBars * (start.speed * position + (last.speed - start.speed) * position * position * 0.5);
    return juce::jlimit (0.01, 1.0, value + range * 0.5 * getWave (shape, cycles + phase + 1.0e-9));
}

VelocityLfo::VelocityLfo (UiContext& c, const std::vector<Note>& notes, LfoSettings& newSettings, NoteLane noteLane)
    : context (c)
    , settings (newSettings)
    , lane (noteLane)
    , endButton (TRANS ("End"))
    , resetButton (TRANS ("Reset"))
    , acceptButton (TRANS ("Accept"))
{
    for (const Note& note : notes)
    {
        firstTick = targets.empty() ? note.getStart() : juce::jmin (firstTick, note.getStart());
        lastTick = juce::jmax (lastTick, note.getStart());
        targets.push_back ({note, getLaneValue (note, lane)});
    }

    const juce::Range<double> full (0.0, 1.0);
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const LfoPoint defaults;
        const size_t kind = i % 3;
        if (i == kPhaseIndex)
        {
            knobs[i] = std::make_unique<Knob> (c, TRANS ("Phase"), full, 0.0);
            knobs[i]->textFromValueFunction = [] (double value)
            { return juce::String (juce::roundToInt (value * 360.0)) + juce::String::charToString (0xb0); };
        }
        else if (kind == 2)
        {
            knobs[i] = std::make_unique<SpeedKnob> (c);
        }
        else
        {
            knobs[i] = std::make_unique<Knob> (c, kind == 0 ? TRANS ("Value") : TRANS ("Range"), full,
                                               kind == 0 ? defaults.value : defaults.range);
            knobs[i]->textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value * 100.0)) + " %"; };
        }
        knobs[i]->setPopupDisplayEnabled (true, false, nullptr);
        knobs[i]->onEdit = [this, i] (float value, juce::UndoManager*)
        {
            *getSetting (i) = static_cast<double> (value);
            apply();
        };
        addAndMakeVisible (*knobs[i]);
    }

    endButton.setTooltip (TRANS ("Lets the wave change from the start values to the end values"));
    endButton.onClick = [this]
    {
        settings.usesEnd = endButton.getToggleState();
        showSettings();
        apply();
    };
    shapeBox.addItemList ({TRANS ("Sine"), TRANS ("Triangle"), TRANS ("Square"), TRANS ("Saw")}, 1);
    shapeBox.onChange = [this]
    {
        settings.shape = static_cast<LfoSettings::Shape> (juce::jmax (0, shapeBox.getSelectedItemIndex()));
        apply();
    };
    resetButton.onClick = [this] { reset(); };
    acceptButton.onClick = [this]
    {
        accept();
        juce::NullCheckedInvocation::invoke (onClose);
    };
    for (juce::Component* child : std::initializer_list<juce::Component*>{&endButton, &shapeBox, &resetButton, &acceptButton})
    {
        child->setWantsKeyboardFocus (false);
        addAndMakeVisible (child);
    }

    setWantsKeyboardFocus (true);
    setSize (kWidth, kHeight);
    showSettings();
    apply();
}

VelocityLfo::~VelocityLfo() { cancel(); }

bool VelocityLfo::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey)
    {
        acceptButton.onClick();
        return true;
    }
    return key.getModifiers().isCommandDown() || key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey;
}

double* VelocityLfo::getSetting (size_t index)
{
    if (index == kPhaseIndex)
        return &settings.phase;

    LfoPoint& point = index < 3 ? settings.start : settings.end;
    const size_t kind = index % 3;
    return kind == 0 ? &point.value : (kind == 1 ? &point.range : &point.speed);
}

void VelocityLfo::showSettings()
{
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        knobs[i]->showValue (*getSetting (i));
        const bool isEnd = i >= 3 && i < kPhaseIndex;
        knobs[i]->setEnabled (!isEnd || settings.usesEnd);
        knobs[i]->setAlpha (knobs[i]->isEnabled() ? 1.0f : 0.35f);
    }
    endButton.setToggleState (settings.usesEnd, juce::dontSendNotification);
    shapeBox.setSelectedItemIndex (static_cast<int> (settings.shape), juce::dontSendNotification);
    repaint();
}

void VelocityLfo::setVelocities (juce::UndoManager* undo)
{
    const double length = static_cast<double> (juce::jmax (static_cast<juce::int64> (1), lastTick - firstTick));
    const double bars = length / static_cast<double> (context.getBarTicks());
    for (Target& target : targets)
    {
        if (target.note.getTree().getParent().isValid())
        {
            const double position = static_cast<double> (target.note.getStart() - firstTick) / length;
            setLaneValue (target.note, lane, static_cast<float> (settings.getValue (position, bars)), undo);
        }
    }
}

void VelocityLfo::restore()
{
    for (Target& target : targets)
    {
        setLaneValue (target.note, lane, target.velocity, nullptr);
    }
}

void VelocityLfo::apply()
{
    if (isPreviewing)
    {
        setVelocities (nullptr);
    }
    repaint();
}

void VelocityLfo::accept()
{
    if (!std::exchange (isPreviewing, false))
        return;

    restore();
    setVelocities (
        context.beginEdit (lane == NoteLane::Velocity ? TRANS ("Velocity wave") : getNoteLaneNames()[static_cast<int> (lane)] + " (LFO)"));
}

void VelocityLfo::cancel()
{
    if (std::exchange (isPreviewing, false))
    {
        restore();
    }
}

void VelocityLfo::reset()
{
    settings = {};
    showSettings();
    apply();
}

void VelocityLfo::paint (juce::Graphics& g)
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    const juce::String name = lane == NoteLane::Velocity ? TRANS ("Velocity wave") : getNoteLaneNames()[static_cast<int> (lane)];
    g.drawText (name + " (LFO)", area.removeFromTop (kTitleHeight), juce::Justification::topLeft);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (TRANS ("Start"), knobs[0]->getX() - 10, area.getY(), kKnobSize + 20, kColumnHeight, juce::Justification::centred);

    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    const std::array<juce::String, 3> names{TRANS ("Value"), TRANS ("Range"), TRANS ("Speed")};
    for (size_t i = 0; i < names.size(); ++i)
    {
        g.drawText (names[i], kMargin, knobs[i]->getY(), 64, kKnobSize, juce::Justification::centredLeft);
    }
    g.drawText (TRANS ("Phase"), knobs[kPhaseIndex]->getX() - 56, knobs[kPhaseIndex]->getY(), 50, kKnobSize,
                juce::Justification::centredRight);

    g.setColour (findColour (themeCanvas));
    g.fillRoundedRectangle (curveArea.toFloat(), 3.0f);
    const double bars =
        static_cast<double> (juce::jmax (static_cast<juce::int64> (1), lastTick - firstTick)) / static_cast<double> (context.getBarTicks());
    const juce::Rectangle<float> curve = curveArea.toFloat().reduced (4.0f);
    juce::Path line;
    for (float x = 0.0f; x <= curve.getWidth(); x += 0.5f)
    {
        const double value = settings.getValue (static_cast<double> (x / curve.getWidth()), bars);
        const juce::Point<float> point (curve.getX() + x, curve.getBottom() - static_cast<float> (value) * curve.getHeight());
        if (line.isEmpty())
        {
            line.startNewSubPath (point);
        }
        line.lineTo (point);
    }
    g.setColour (findColour (themeAccent));
    g.strokePath (line, juce::PathStrokeType (1.5f));
}

void VelocityLfo::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).withTrimmedTop (kTitleHeight);
    juce::Rectangle<int> columns = area.removeFromTop (kColumnHeight + 3 * kKnobRow).withTrimmedLeft (64);
    const juce::Rectangle<int> startColumn = columns.removeFromLeft (columns.getWidth() / 2);
    endButton.setBounds (columns.withHeight (kColumnHeight).withSizeKeepingCentre (70, 22));
    for (int i = 0; i < 6; ++i)
    {
        const juce::Rectangle<int>& column = i < 3 ? startColumn : columns;
        knobs[static_cast<size_t> (i)]->setBounds (
            column.withTrimmedTop (kColumnHeight + (i % 3) * kKnobRow).withHeight (kKnobRow).withSizeKeepingCentre (kKnobSize, kKnobSize));
    }

    juce::Rectangle<int> shape = area.removeFromTop (kKnobRow);
    knobs[kPhaseIndex]->setBounds (shape.removeFromRight (kKnobSize).withSizeKeepingCentre (kKnobSize, kKnobSize));
    shapeBox.setBounds (shape.removeFromLeft (116).withSizeKeepingCentre (116, 26));
    area.removeFromTop (4);
    curveArea = area.removeFromTop (kCurveHeight);
    juce::Rectangle<int> buttons = area.removeFromBottom (26);
    resetButton.setBounds (buttons.removeFromLeft (108));
    acceptButton.setBounds (buttons.removeFromRight (108));
}
} // namespace syntra
