#pragma once

#include "ui/EditThrottle.h"
#include "ui/EndlessDrag.h"
#include "ui/Theme.h"
#include "ui/UiContext.h"

#include <optional>

namespace syntra
{
constexpr float kFineFactor = 0.1f;

class FollowPause final
{
public:
    explicit FollowPause (const UiContext& context);

    void begin();
    void end() { until = 0; }
    bool isActive() const;

private:
    const UiContext& context;
    juce::uint32 until = 0;
    int startsBefore = 0;
};

class ParameterSlider : public juce::Slider
{
public:
    ParameterSlider (UiContext& context, const juce::String& editName, SliderStyle style, juce::Range<double> range, double defaultValue);

    std::function<void (float, juce::UndoManager*)> onEdit;
    std::function<void()> onMenu;

    void showValue (double value);
    void setHint (const juce::String& newHint) { hint = newHint; }
    void setEditsImmediately (bool shouldEditImmediately) { editsImmediately = shouldEditImmediately; }
    void stepValue (float steps, const juce::ModifierKeys& mods);
    void setInitialValue (double value) { initialValue = value; }
    void reset() { setValue (initialValue, juce::sendNotificationSync); }

    juce::String getTooltip() override;
    void mouseDown (const juce::MouseEvent& event) override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseUp (const juce::MouseEvent& event) override;
    void mouseEnter (const juce::MouseEvent& event) override;
    void mouseMove (const juce::MouseEvent& event) override;
    void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    double snapValue (double attemptedValue, DragMode mode) override;
    void modifierKeysChanged (const juce::ModifierKeys&) override {}

protected:
    virtual double getSnappedValue (double exactValue);
    virtual double getScrolledValue (float notches, const juce::ModifierKeys& mods);
    void changeValue (double value, bool continuesEdit);

private:
    bool reactsToScrolling() const;
    double limitToRange (double proportion);
    void showPopup (const juce::MouseEvent& event);
    void dragEndlessly (const juce::MouseEvent& event);
    void startedDragging() override;
    void stoppedDragging() override;
    void valueChanged() override;
    void sendEdit();
    void sendWaitingEdit();

    UiContext& context;
    juce::String editName;
    juce::String hint;
    double initialValue;
    juce::Point<float> lastPosition;
    juce::Point<float> scaledPosition;
    static constexpr int kMoveIntervalMs = 10;

    EndlessDrag endlessDrag;
    EditThrottle moves{kMoveIntervalMs};
    double exactProportion = 0.0;
    bool cursorHidden = false;
    juce::ModifierKeys dragModifiers;
    juce::Point<float> enteredAt;
    bool scrollReady = false;
    juce::uint32 lastWheelTime = 0;
    bool dragging = false;
    bool continuing = false;
    bool editsImmediately = false;
    bool editWaiting = false;
    juce::uint32 lastEditTime = 0;
    juce::TimedCallback editTimer{[this] { sendWaitingEdit(); }};
};

class Knob final : public ParameterSlider
{
public:
    Knob (UiContext& context, const juce::String& editName, juce::Range<double> range, double defaultValue);
};

class NameEditor final : public juce::TextEditor
{
public:
    NameEditor();

    void open (juce::Rectangle<int> area, const juce::String& name, std::function<void (const juce::String&)> newOnRename);
    void close() { finish (true); }

private:
    void finish (bool accept);

    std::function<void (const juce::String&)> onRename;
};

class ValueBox final : public ParameterSlider
{
public:
    ValueBox (UiContext& context, const juce::String& editName, juce::Range<double> range, double step, double defaultValue,
              double pixelsPerStep);

    void setDirectEntry (bool shouldAllow) { directEntry = shouldAllow; }
    bool isTyping() const { return editor.isVisible(); }

    void paint (juce::Graphics& g) override;
    void mouseDoubleClick (const juce::MouseEvent& event) override;

private:
    double getSnappedValue (double exactValue) override;
    double getScrolledValue (float notches, const juce::ModifierKeys& mods) override;
    void enterText (const juce::String& text);

    NameEditor editor;
    bool directEntry = false;
    float wheelDistance = 0.0f;
};

class LedButton final : public juce::Button
{
public:
    LedButton (const juce::String& tooltip, ThemeColour colour);

    std::function<void (bool)> onPress;

private:
    void clicked (const juce::ModifierKeys& modifiers) override;
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    ThemeColour litColour;
};

class LevelMeter final : public juce::Component, private juce::Timer
{
public:
    LevelMeter (UiContext& context, int insert);

    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;

    UiContext& context;
    int insert;
    MeterReading shown;
};

class Playhead final : public juce::Component, private juce::Timer
{
public:
    static constexpr int kWidth = 13;
    static constexpr int kHeadHeight = 9;

    explicit Playhead (std::function<std::optional<float>()> position, bool hasLine = true);

    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;

    std::function<std::optional<float>()> getPosition;
    bool hasLine;
};

juce::Point<float> getScaledDrag (const juce::MouseEvent& event, juce::Point<float>& lastPosition);
juce::String formatFader (double value);
juce::String formatPan (double value);
juce::String formatPosition (juce::int64 tick, juce::int64 barTicks, juce::int64 beatTicks);
juce::String formatExactPosition (juce::int64 tick, juce::int64 barTicks, juce::int64 beatTicks);
juce::String formatLength (juce::int64 ticks, juce::int64 beatTicks);
void drawCursorTip (juce::Graphics& g, juce::Rectangle<int> area, juce::Point<float> cursor, const juce::String& text,
                    const juce::Component& colours);
void scrollIntoView (juce::Viewport& viewport, juce::Rectangle<int> area);
void drawInsertionLine (juce::Graphics& g, juce::Rectangle<float> line, juce::Colour colour);
void drawEmptyHint (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text, juce::Colour colour);
} // namespace syntra
