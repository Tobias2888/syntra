#include "ui/Controls.h"

#include "ui/Cursors.h"

namespace syntra
{
namespace
{
    constexpr juce::uint32 kFollowPauseMs = 1500;
    constexpr juce::uint32 kEditIntervalMs = 40;
    constexpr float kMeterFloorDb = -60.0f;
    constexpr float kMeterCeilingDb = 6.0f;
    constexpr float kMeterHighDb = -9.0f;
    constexpr float kThumbGrabDistance = 12.0f;
    constexpr float kWheelNotch = 50.0f / 256.0f;
    constexpr float kNumberWheelStep = 0.6f;
    constexpr double kWheelShare = 0.02;
    constexpr double kSnapSteps = 20.0;
    constexpr double kSnapTolerance = 0.000001;
    constexpr int kPopupMs = 900;
    constexpr juce::uint32 kWheelEditMs = 800;

    float levelToProportion (float gain)
    {
        const float db = juce::Decibels::gainToDecibels (gain, kMeterFloorDb);
        return juce::jlimit (0.0f, 1.0f, (db - kMeterFloorDb) / (kMeterCeilingDb - kMeterFloorDb));
    }
} // namespace

ParameterSlider::ParameterSlider (UiContext& c, const juce::String& name, SliderStyle style, juce::Range<double> range, double defaultValue)
    : Slider (style, NoTextBox), context (c), editName (name), initialValue (defaultValue)
{
    setRange (range.getStart(), range.getEnd());
    setValue (defaultValue, juce::dontSendNotification);
    setScrollWheelEnabled (false);
    setVelocityModeParameters (1.0, 1, 0.0, false);
    setWantsKeyboardFocus (false);
    setBufferedToImage (true);
    setMouseCursor (style == LinearVertical ? getOpenHandCursor() : juce::MouseCursor (juce::MouseCursor::UpDownResizeCursor));
}

void ParameterSlider::showValue (double value)
{
    if (!dragging)
    {
        setValue (value, juce::dontSendNotification);
    }
}

juce::String ParameterSlider::getTooltip()
{
    juce::StringArray lines{editName + " (" + getTextFromValue (getValue()) + ")", hint};
    if (onMenu != nullptr)
    {
        lines.add (TRANS ("Right click resets, Ctrl+right click shows more"));
    }
    lines.removeEmptyStrings();
    return lines.joinIntoString ("\n");
}

void ParameterSlider::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isMiddleButtonDown())
        return;

    if (event.mods.isAltDown() && isEnabled() && !dragging)
    {
        reset();
        return;
    }
    if (!event.mods.isPopupMenu())
    {
        dragModifiers = event.mods;
        lastPosition = event.position;
        scaledPosition = event.position;
        endlessDrag.start (localPointToGlobal (event.position));
        const float thumb = getSliderStyle() == LinearVertical ? getPositionOfValue (getValue()) : event.position.y;
        if (event.mods.isShiftDown() || std::abs (thumb - event.position.y) < kThumbGrabDistance)
        {
            scaledPosition.y = thumb;
        }
        Slider::mouseDown (event.withNewPosition (scaledPosition));
        return;
    }
    if (dragging || !isEnabled())
        return;
    if (event.mods.isCtrlDown() && onMenu != nullptr)
    {
        onMenu();
        return;
    }

    reset();
}

void ParameterSlider::mouseDrag (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu() || event.mods.isMiddleButtonDown())
        return;

    dragModifiers = event.mods;
    if (getSliderStyle() == LinearVertical && dragging)
    {
        scaledPosition += getScaledDrag (event, lastPosition);
        moves.run ([this, moved = event.withNewPosition (scaledPosition)] { Slider::mouseDrag (moved); });
        return;
    }
    if (dragging)
    {
        dragEndlessly (event);
    }
}

void ParameterSlider::dragEndlessly (const juce::MouseEvent& event)
{
    juce::MouseInputSource source = event.source;
    const bool movesCursor = isShowing() && source.isMouse() && event.mouseWasDraggedSinceMouseDown();
    if (movesCursor && !std::exchange (cursorHidden, true))
    {
        setMouseCursor (juce::MouseCursor::NoCursor);
    }

    const juce::Displays::Display* display =
        movesCursor ? juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()) : nullptr;
    const juce::Rectangle<float> screen = display != nullptr ? display->logicalBounds.toFloat() : juce::Rectangle<float>();
    juce::Point<float> delta = endlessDrag.move (localPointToGlobal (event.position), screen,
                                                 [&source] (juce::Point<float> position) { source.setScreenPosition (position); });
    delta *= event.mods.isShiftDown() ? kFineFactor : 1.0f;

    const float distance = getSliderStyle() == RotaryHorizontalVerticalDrag ? delta.x - delta.y : -delta.y;
    exactProportion = juce::jlimit (0.0, 1.0, exactProportion + static_cast<double> (distance) / getMouseDragSensitivity());
    const double value = proportionOfLengthToValue (exactProportion);
    moves.run ([this, target = event.mods.isCommandDown() ? getSnappedValue (value) : value]
               { setValue (target, juce::sendNotificationSync); });
}

void ParameterSlider::mouseUp (const juce::MouseEvent& event)
{
    if (!dragging)
        return;

    moves.finish();
    if (std::exchange (cursorHidden, false))
    {
        juce::MouseInputSource source = event.source;
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        source.setScreenPosition (source.getLastMouseDownPosition());
    }
    Slider::mouseUp (event);
}

void ParameterSlider::startedDragging()
{
    context.beginEdit (editName);
    dragging = true;
    exactProportion = valueToProportionOfLength (getValue());
    if (getSliderStyle() == LinearVertical)
    {
        setMouseCursor (getClosedHandCursor());
    }
}

void ParameterSlider::stoppedDragging()
{
    sendWaitingEdit();
    dragging = false;
    if (getSliderStyle() == LinearVertical)
    {
        setMouseCursor (getOpenHandCursor());
    }
}

void ParameterSlider::valueChanged()
{
    const juce::uint32 elapsed = juce::Time::getMillisecondCounter() - lastEditTime;
    if (dragging && !editsImmediately && elapsed < kEditIntervalMs)
    {
        editWaiting = true;
        editTimer.startTimer (static_cast<int> (kEditIntervalMs - elapsed));
        return;
    }

    sendEdit();
}

void ParameterSlider::sendWaitingEdit()
{
    editTimer.stopTimer();
    if (editWaiting)
    {
        sendEdit();
    }
}

void ParameterSlider::sendEdit()
{
    editWaiting = false;
    lastEditTime = juce::Time::getMillisecondCounter();
    if (onEdit == nullptr)
        return;

    onEdit (static_cast<float> (getValue()), dragging || continuing ? context.continueEdit() : context.beginEdit (editName));
}

void ParameterSlider::changeValue (double value, bool continuesEdit)
{
    const juce::ScopedValueSetter<bool> scope (continuing, continuesEdit);
    setValue (value, juce::sendNotificationSync);
}

double ParameterSlider::limitToRange (double proportion) { return proportionOfLengthToValue (juce::jlimit (0.0, 1.0, proportion)); }

double ParameterSlider::getSnappedValue (double exactValue)
{
    return limitToRange (std::round (valueToProportionOfLength (exactValue) * kSnapSteps) / kSnapSteps);
}

double ParameterSlider::snapValue (double attemptedValue, DragMode mode)
{
    return mode != notDragging && dragModifiers.isCommandDown() ? getSnappedValue (attemptedValue) : attemptedValue;
}

double ParameterSlider::getScrolledValue (float notches, const juce::ModifierKeys& mods)
{
    const double proportion = valueToProportionOfLength (getValue());
    if (mods.isCommandDown())
    {
        const double step = proportion * kSnapSteps;
        const double next = notches > 0.0f ? std::floor (step + kSnapTolerance) + 1.0 : std::ceil (step - kSnapTolerance) - 1.0;
        return limitToRange (next / kSnapSteps);
    }

    const double moved = static_cast<double> (notches) * kWheelShare * (mods.isShiftDown() ? kFineFactor : 1.0f);
    const double value = limitToRange (proportion + moved);
    const double previousDistance = getValue() - initialValue;
    const bool passesDefault = previousDistance * (value - initialValue) < 0.0 && std::abs (previousDistance) > kSnapTolerance;
    return passesDefault ? initialValue : value;
}

void ParameterSlider::mouseEnter (const juce::MouseEvent& event)
{
    enteredAt = localPointToGlobal (event.position);
    scrollReady = false;
    Slider::mouseEnter (event);
}

void ParameterSlider::mouseMove (const juce::MouseEvent& event)
{
    scrollReady = scrollReady || localPointToGlobal (event.position).getDistanceFrom (enteredAt) > 0.5f;
    Slider::mouseMove (event);
}

bool ParameterSlider::reactsToScrolling() const
{
    const ScrollOptions& options = context.scrolling;
    if (!options.enabled)
        return false;
    if (getSliderStyle() == LinearVertical)
        return options.sliders;

    return getSliderStyle() == LinearBarVertical ? options.numbers : options.knobs;
}

void ParameterSlider::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const bool sideways = std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
    if (!reactsToScrolling() || !scrollReady || !isEnabled() || event.mods.isAnyMouseButtonDown() ||
        (sideways && !event.mods.isShiftDown()))
    {
        Component::mouseWheelMove (event, wheel);
        return;
    }

    const float moved = (sideways ? wheel.deltaX : wheel.deltaY) * (wheel.isReversed ? -1.0f : 1.0f);
    if (juce::approximatelyEqual (moved, 0.0f))
        return;

    const float direction = moved > 0.0f ? 1.0f : -1.0f;
    stepValue (wheel.isSmooth ? moved / kWheelNotch : direction, event.mods);
    showPopup (event);
}

void ParameterSlider::stepValue (float steps, const juce::ModifierKeys& mods)
{
    const double value = getScrolledValue (steps, mods);
    const juce::uint32 now = juce::Time::getMillisecondCounter();
    const bool continuesEdit = now - std::exchange (lastWheelTime, now) < kWheelEditMs;
    changeValue (value, continuesEdit);
}

void ParameterSlider::showPopup (const juce::MouseEvent& event)
{
    if (!isShowing() || getSliderStyle() == LinearBarVertical)
        return;

    setPopupDisplayEnabled (true, true, nullptr, kPopupMs);
    Slider::mouseMove (event);
    setPopupDisplayEnabled (true, false, nullptr, kPopupMs);
}

Knob::Knob (UiContext& c, const juce::String& name, juce::Range<double> range, double defaultValue)
    : ParameterSlider (c, name, RotaryHorizontalVerticalDrag, range, defaultValue)
{
    setPopupDisplayEnabled (true, false, nullptr);
}

ValueBox::ValueBox (UiContext& c, const juce::String& name, juce::Range<double> range, double step, double defaultValue,
                    double pixelsPerStep)
    : ParameterSlider (c, name, LinearBarVertical, range, defaultValue)
{
    setRange (range, step);
    setValue (defaultValue, juce::dontSendNotification);
    setSliderSnapsToMousePosition (false);
    setMouseDragSensitivity (juce::roundToInt (range.getLength() / step * pixelsPerStep));
    editor.setJustification (juce::Justification::centred);
    editor.setInputRestrictions (8, "0123456789.,");
    addChildComponent (editor);
}

double ValueBox::getSnappedValue (double exactValue) { return std::round (exactValue); }

double ValueBox::getScrolledValue (float notches, const juce::ModifierKeys& mods)
{
    wheelDistance = (wheelDistance * notches < 0.0f ? 0.0f : wheelDistance) + notches;
    if (std::abs (wheelDistance) < kNumberWheelStep)
        return getValue();

    const bool up = std::exchange (wheelDistance, 0.0f) > 0.0f;
    if (mods.isShiftDown() && !mods.isCommandDown())
        return getValue() + (up ? getInterval() : -getInterval());

    return up ? std::floor (getValue() + 1.0) : std::ceil (getValue() - 1.0);
}

void ValueBox::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (!directEntry || !event.mods.isLeftButtonDown())
        return;

    editor.applyFontToAllText (juce::FontOptions (juce::jmin (15.0f, static_cast<float> (getHeight()) * 0.55f)));
    editor.open (getLocalBounds(), getTextFromValue (getValue()), [this] (const juce::String& text) { enterText (text); });
}

void ValueBox::enterText (const juce::String& text)
{
    const juce::String number = text.replaceCharacter (',', '.');
    if (number.containsAnyOf ("0123456789"))
    {
        changeValue (number.getDoubleValue(), false);
    }
}

void ValueBox::paint (juce::Graphics& g)
{
    g.setColour (findColour (themeCanvas));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (findColour (themeGridStrong));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f, 1.0f);
    g.setColour (findColour (themeText));
    g.setFont (juce::FontOptions (juce::jmin (15.0f, static_cast<float> (getHeight()) * 0.55f)));
    g.drawText (getTextFromValue (getValue()), getLocalBounds(), juce::Justification::centred);
}

LedButton::LedButton (const juce::String& tooltip, ThemeColour colour) : Button (tooltip), litColour (colour)
{
    setTooltip (tooltip);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void LedButton::clicked (const juce::ModifierKeys& modifiers) { juce::NullCheckedInvocation::invoke (onPress, modifiers.isCommandDown()); }

void LedButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const juce::Rectangle<float> area = getLocalBounds().toFloat();
    const float size = juce::jmin (area.getWidth(), area.getHeight(), 14.0f) - 4.0f;
    const juce::Rectangle<float> led = juce::Rectangle<float> (size, size).withCentre (area.getCentre());
    const juce::Colour lit = findColour (litColour);
    if (getToggleState())
    {
        g.setColour (lit.withAlpha (0.25f));
        g.fillEllipse (led.expanded (2.0f));
    }

    g.setColour (getToggleState() ? lit : findColour (themeBackground));
    g.fillEllipse (led);
    g.setColour (highlighted ? findColour (themeText) : findColour (themeOutline));
    g.drawEllipse (led, 1.0f);
}

NameEditor::NameEditor()
{
    setVisible (false);
    setFont (juce::FontOptions (12.5f));
    setIndents (4, 2);
    onReturnKey = [this] { finish (true); };
    onEscapeKey = [this] { finish (false); };
    onFocusLost = [this]
    {
        if (!hasKeyboardFocus (true))
        {
            finish (true);
        }
    };
}

void NameEditor::open (juce::Rectangle<int> area, const juce::String& name, std::function<void (const juce::String&)> newOnRename)
{
    onRename = std::move (newOnRename);
    setBounds (area);
    setText (name, juce::dontSendNotification);
    setVisible (true);
    toFront (false);
    grabKeyboardFocus();
    selectAll();
}

void NameEditor::finish (bool accept)
{
    const std::function<void (const juce::String&)> rename = std::exchange (onRename, nullptr);
    const juce::String name = getText().trim();
    setVisible (false);
    if (accept && rename != nullptr && name.isNotEmpty())
    {
        rename (name);
    }
}

LevelMeter::LevelMeter (UiContext& c, int insertIndex) : context (c), insert (insertIndex)
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

void LevelMeter::paint (juce::Graphics& g)
{
    const juce::Rectangle<float> area = getLocalBounds().toFloat();
    const float gap = 1.0f;
    const float barWidth = (area.getWidth() - gap) * 0.5f;
    const float highY = area.getBottom() - area.getHeight() * levelToProportion (juce::Decibels::decibelsToGain (kMeterHighDb));
    const float zeroY = area.getBottom() - area.getHeight() * levelToProportion (1.0f);

    for (int channel = 0; channel < 2; ++channel)
    {
        const float level = levelToProportion (channel == 0 ? shown.peakL : shown.peakR);
        const juce::Rectangle<float> bar (area.getX() + static_cast<float> (channel) * (barWidth + gap), area.getY(), barWidth,
                                          area.getHeight());
        g.setColour (findColour (themeBackground));
        g.fillRect (bar);

        juce::ColourGradient gradient =
            juce::ColourGradient::vertical (findColour (themeWarning), bar.getY(), findColour (themeMeter), bar.getBottom());
        gradient.addColour ((zeroY - bar.getY()) / bar.getHeight(), findColour (themeWarning));
        gradient.addColour ((highY - bar.getY()) / bar.getHeight(), findColour (themeMeterHigh));
        gradient.addColour (juce::jmin (1.0f, (highY - bar.getY()) / bar.getHeight() + 0.25f), findColour (themeMeter));
        g.setGradientFill (gradient);
        g.fillRect (bar.withTop (bar.getBottom() - bar.getHeight() * level));
    }
}

void LevelMeter::timerCallback()
{
    const MeterReading reading = context.getMeter (insert);
    const float change = juce::jmax (std::abs (reading.peakL - shown.peakL), std::abs (reading.peakR - shown.peakR));
    if (change < 0.0005f)
        return;

    shown = reading;
    repaint();
}

FollowPause::FollowPause (const UiContext& c) : context (c) {}

void FollowPause::begin()
{
    until = juce::Time::getMillisecondCounter() + kFollowPauseMs;
    startsBefore = context.getNumStarts();
}

bool FollowPause::isActive() const { return juce::Time::getMillisecondCounter() < until && context.getNumStarts() == startsBefore; }

Playhead::Playhead (std::function<std::optional<float>()> position, bool showsLine)
    : getPosition (std::move (position)), hasLine (showsLine)
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (60);
}

void Playhead::paint (juce::Graphics& g)
{
    const juce::Rectangle<float> area = getLocalBounds().toFloat();
    const float centre = area.getCentreX();
    const juce::Colour colour = findColour (themeMeter);
    if (hasLine)
    {
        g.setColour (colour.withAlpha (0.18f));
        g.fillRect (area.withTrimmedTop (static_cast<float> (kHeadHeight)).withSizeKeepingCentre (5.0f, area.getHeight()));
        g.setColour (colour);
        g.fillRect (area.withTop (static_cast<float> (kHeadHeight) - 1.0f).withX (centre - 0.75f).withWidth (1.5f));
    }

    g.setColour (colour);
    juce::Path head;
    head.addTriangle (0.5f, 0.0f, area.getRight() - 0.5f, 0.0f, centre, static_cast<float> (kHeadHeight) + 1.0f);
    g.fillPath (head);
    g.setColour (colour.darker (0.6f));
    g.strokePath (head, juce::PathStrokeType (0.8f));
}

void Playhead::timerCallback()
{
    const std::optional<float> position = getPosition();
    setVisible (position.has_value());
    if (position.has_value())
    {
        setTopLeftPosition (juce::roundToInt (*position) - kWidth / 2, getY());
    }
}

juce::Point<float> getScaledDrag (const juce::MouseEvent& event, juce::Point<float>& lastPosition)
{
    const juce::Point<float> delta = event.position - lastPosition;
    lastPosition = event.position;
    return event.mods.isShiftDown() ? delta * kFineFactor : delta;
}

juce::String formatFader (double value)
{
    const float gain = faderToGain (static_cast<float> (value));
    return gain <= 0.001f ? TRANS ("Muted") : juce::String (juce::Decibels::gainToDecibels (gain), 1) + " dB";
}

juce::String formatPan (double value)
{
    const int percent = juce::roundToInt (std::abs (value) * 100.0);
    if (percent == 0)
        return TRANS ("Centre");

    return juce::String (percent) + "% " + (value < 0.0 ? TRANS ("left") : TRANS ("right"));
}

juce::String formatPosition (juce::int64 tick, juce::int64 barTicks, juce::int64 beatTicks)
{
    const juce::int64 bar = tick / barTicks + 1;
    const juce::int64 beat = (tick % barTicks) / beatTicks + 1;
    const juce::int64 step = (tick % beatTicks) / (kPpq / 4) + 1;
    return juce::String (bar).paddedLeft ('0', 3) + ":" + juce::String (beat).paddedLeft ('0', 2) + ":" +
           juce::String (step).paddedLeft ('0', 2);
}

juce::String formatExactPosition (juce::int64 tick, juce::int64 barTicks, juce::int64 beatTicks)
{
    const juce::int64 remainder = (tick % beatTicks) % (kPpq / 4);
    const juce::String position = formatPosition (tick, barTicks, beatTicks);
    return remainder == 0 ? position : position + " +" + juce::String (remainder);
}

juce::String formatLength (juce::int64 ticks, juce::int64 beatTicks)
{
    const double beats = static_cast<double> (ticks) / static_cast<double> (beatTicks);
    return TRANS ("Length") + " " + juce::String (beats, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " " + TRANS ("beats");
}

void drawCursorTip (juce::Graphics& g, juce::Rectangle<int> area, juce::Point<float> cursor, const juce::String& text,
                    const juce::Component& colours)
{
    if (text.isEmpty())
        return;

    const juce::Font font (juce::FontOptions (12.0f));
    const int width = juce::GlyphArrangement::getStringWidthInt (font, text) + 14;
    const juce::Rectangle<float> box = juce::Rectangle<int> (juce::roundToInt (cursor.x) + 14, juce::roundToInt (cursor.y) + 16, width, 22)
                                           .constrainedWithin (area)
                                           .toFloat();
    g.setColour (colours.findColour (themePanelHeader));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (colours.findColour (themeOutline));
    g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (colours.findColour (themeText));
    g.setFont (font);
    g.drawText (text, box, juce::Justification::centred);
}

void scrollIntoView (juce::Viewport& viewport, juce::Rectangle<int> area)
{
    const juce::Point<int> position = viewport.getViewPosition();
    const int x = juce::jlimit (juce::jmin (area.getX(), area.getRight() - viewport.getViewWidth()), area.getX(), position.x);
    const int y = juce::jlimit (juce::jmin (area.getY(), area.getBottom() - viewport.getViewHeight()), area.getY(), position.y);
    viewport.setViewPosition (x, y);
}

void drawInsertionLine (juce::Graphics& g, juce::Rectangle<float> line, juce::Colour colour)
{
    g.setColour (colour.withAlpha (0.25f));
    g.fillRoundedRectangle (line.expanded (0.0f, 2.0f), 3.0f);
    g.setColour (colour);
    g.fillRoundedRectangle (line, 1.0f);
    g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({line.getX() + 2.0f, line.getCentreY()}));
}

void drawEmptyHint (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text, juce::Colour colour)
{
    g.setColour (colour);
    g.setFont (juce::FontOptions (14.0f));
    g.drawFittedText (text, area.reduced (16), juce::Justification::centred, 3);
}
} // namespace syntra
