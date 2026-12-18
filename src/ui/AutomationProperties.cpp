#include "ui/AutomationProperties.h"

#include "ui/EditThrottle.h"

namespace syntra
{
namespace
{
    constexpr int kWidth = 680;
    constexpr int kHeight = 330;
    constexpr int kMargin = 12;
    constexpr int kHeaderHeight = 26;
    constexpr int kHintHeight = 20;
    constexpr int kGap = 8;
    constexpr float kCanvasInset = 8.0f;
    constexpr float kLabelWidth = 56.0f;
    constexpr float kNarrowestBeat = 9.0f;
    constexpr int kRefreshRate = 24;
} // namespace

class AutomationProperties::Canvas final : public juce::Component, private juce::Timer
{
public:
    Canvas (UiContext& c, const Clip& shownClip, const Automation& shown) : context (c), clip (shownClip), automation (shown), curve (c)
    {
        startTimerHz (kRefreshRate);
    }

    ~Canvas() override { stopTimer(); }

    AutomationCurve::View getView() const
    {
        AutomationCurve::View view;
        view.area = getLocalBounds().toFloat().reduced (kCanvasInset).withTrimmedLeft (kLabelWidth);
        view.overhang = kCanvasInset;
        view.highest = curve.getHighest (automation);
        view.pixelsPerTick =
            static_cast<double> (view.area.getWidth()) / static_cast<double> (juce::jmax (static_cast<juce::int64> (1), clip.getLength()));
        view.offset = clip.getOffset();
        view.origin = clip.getStart() - clip.getOffset();
        view.snapTicks = showsBeats (view) ? context.getBeatTicks() / 4 : context.getBeatTicks();
        return view;
    }

    void paint (juce::Graphics& g) override
    {
        const AutomationCurve::View view = getView();
        g.setColour (findColour (themeCanvas));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        paintGrid (g, view);
        AutomationCurve::paint (g, automation, view, findColour (themeAccent), true, curve.isDragging() ? curve.getDragged() : hovered,
                                *this);
        paintPlayhead (g, view);
        if (curve.isDragging())
        {
            drawCursorTip (g, getLocalBounds(), mouse, curve.getText (view), *this);
        }
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const AutomationCurve::Hit hit = AutomationCurve::find (automation, getView(), event.position);
        setMouseCursor (hit.kind == AutomationCurve::Hit::Kind::Bend    ? juce::MouseCursor::UpDownResizeCursor
                        : hit.kind == AutomationCurve::Hit::Kind::Point ? juce::MouseCursor::PointingHandCursor
                                                                        : juce::MouseCursor::CrosshairCursor);
        if (std::exchange (hovered, hit) != hit)
        {
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = {};
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        const AutomationCurve::View view = getView();
        const AutomationCurve::Hit hit = AutomationCurve::find (automation, view, event.position);
        const bool overHandle = hit.kind == AutomationCurve::Hit::Kind::Point || hit.kind == AutomationCurve::Hit::Kind::Bend;
        mouse = event.position;
        if (event.mods.isMiddleButtonDown())
            return;
        if (event.mods.isPopupMenu())
        {
            curve.showMenu (automation, hit, *this);
            return;
        }
        if (overHandle)
        {
            curve.press (automation, view, hit, event);
        }
        else
        {
            curve.addPoint (automation, view, event);
        }
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        mouse = event.position;
        if (curve.isDragging())
        {
            edits.run (
                [this, position = event.position, mods = event.mods]
                {
                    curve.drag (getView(), position, mods);
                    repaint();
                });
        }
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        edits.finish();
        curve.release();
        mouseMove (event);
        repaint();
    }

private:
    bool showsBeats (const AutomationCurve::View& view) const
    {
        return static_cast<double> (context.getBeatTicks()) * view.pixelsPerTick > static_cast<double> (kNarrowestBeat);
    }

    void paintGrid (juce::Graphics& g, const AutomationCurve::View& view) const
    {
        const juce::int64 bar = context.getBarTicks();
        juce::int64 step = showsBeats (view) ? context.getBeatTicks() : bar;
        while (static_cast<double> (step) * view.pixelsPerTick < static_cast<double> (kNarrowestBeat))
        {
            step *= 2;
        }

        g.setFont (juce::FontOptions (10.0f));
        float labelEnd = 0.0f;
        const juce::int64 first = (clip.getStart() + step - 1) / step * step;
        for (juce::int64 tick = first; tick <= clip.getStart() + clip.getLength(); tick += step)
        {
            const float x = view.getX (tick - view.origin);
            const bool isBar = tick % bar == 0;
            g.setColour (findColour (isBar ? themeGridStrong : themeGrid));
            g.drawVerticalLine (juce::roundToInt (x), view.area.getY(), view.area.getBottom());
            if (isBar && x >= labelEnd && x < view.area.getRight() - 12.0f)
            {
                g.setColour (findColour (themeTextDim));
                g.drawText (juce::String (tick / bar + 1), juce::Rectangle<float> (x + 3.0f, view.area.getY(), 30.0f, 12.0f),
                            juce::Justification::centredLeft);
                labelEnd = x + 30.0f;
            }
        }
        for (const float proportion : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
        {
            const float value = proportion * view.highest;
            const float y = view.getY (value);
            g.setColour (findColour (themeGrid));
            g.drawHorizontalLine (juce::roundToInt (y), view.area.getX(), view.area.getRight());
            g.setColour (findColour (themeTextDim));
            g.drawText (formatTargetValue (context, automation.getTarget(), value),
                        juce::Rectangle<float> (view.area.getX() - kLabelWidth, y - 6.0f, kLabelWidth - 7.0f, 12.0f),
                        juce::Justification::centredRight);
        }
    }

    std::optional<float> getPlayheadX() const
    {
        const TransportState transport = context.engine.getTransportState();
        const juce::int64 tick = transport.tick - clip.getStart();
        if (transport.mode != PlayMode::Song || !juce::isPositiveAndBelow (tick, clip.getLength()))
            return std::nullopt;

        return getView().getX (tick + clip.getOffset());
    }

    void paintPlayhead (juce::Graphics& g, const AutomationCurve::View& view) const
    {
        const std::optional<float> x = getPlayheadX();
        if (x.has_value())
        {
            g.setColour (findColour (themeMeter));
            g.fillRect (*x - 0.75f, view.area.getY(), 1.5f, view.area.getHeight());
        }
    }

    void timerCallback() override
    {
        const std::optional<float> x = getPlayheadX();
        if (std::exchange (shownPlayhead, x) != x)
        {
            repaint();
        }
    }

    UiContext& context;
    Clip clip;
    Automation automation;
    AutomationCurve curve;
    AutomationCurve::Hit hovered;
    EditThrottle edits;
    juce::Point<float> mouse;
    std::optional<float> shownPlayhead;
};

AutomationProperties::AutomationProperties (UiContext& c, const Clip& shownClip)
    : ModelView (c)
    , clip (shownClip)
    , automation (c.project.findAutomation (shownClip.getRefId()))
    , shapeButton (TRANS ("Ready-made curves"))
    , deleteButton (TRANS ("Delete"))
    , canvas (std::make_unique<Canvas> (c, clip, automation))
{
    name.setEditable (true);
    name.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    name.setTooltip (TRANS ("Click to rename"));
    name.onTextChange = [this]
    {
        const juce::String text = name.getText().trim();
        if (text.isNotEmpty() && text != automation.getName())
        {
            automation.setName (text, context.beginEdit (TRANS ("Rename automation")));
        }
        name.setText (automation.getName(), juce::dontSendNotification);
    };
    shapeButton.onClick = [this] { showShapes(); };
    deleteButton.onClick = [this]
    {
        juce::NullCheckedInvocation::invoke (onClose);
        juce::NullCheckedInvocation::invoke (onDelete);
    };
    for (juce::TextButton* button : {&shapeButton, &deleteButton})
    {
        button->setWantsKeyboardFocus (false);
        addAndMakeVisible (*button);
    }
    addAndMakeVisible (name);
    addAndMakeVisible (*canvas);
    setSize (kWidth, kHeight);
    modelChanged();
}

AutomationProperties::~AutomationProperties() = default;

juce::Component& AutomationProperties::getCanvas() { return *canvas; }

AutomationCurve::View AutomationProperties::getView() const { return canvas->getView(); }

bool AutomationProperties::showsValue (const juce::ValueTree& tree, const juce::Identifier&) const { return tree.hasType (ids::POINT); }

void AutomationProperties::modelChanged()
{
    if (!clip.getTree().getParent().isValid() || !automation.isValid() || !automation.getTree().getParent().isValid())
    {
        juce::NullCheckedInvocation::invoke (onClose);
        return;
    }
    if (!name.isBeingEdited())
    {
        name.setText (automation.getName(), juce::dontSendNotification);
    }
    canvas->repaint();
}

void AutomationProperties::showShapes()
{
    const juce::Component::SafePointer<AutomationProperties> self (this);
    juce::PopupMenu menu;
    for (const AutomationShapeInfo& info : getAutomationShapes (automation.getTarget()))
    {
        menu.addItem (TRANS (info.name),
                      [self, shape = info.shape]
                      {
                          if (self != nullptr)
                          {
                              const juce::Range<juce::int64> range =
                                  juce::Range<juce::int64>::withStartAndLength (self->clip.getOffset(), self->clip.getLength());
                              applyAutomationShape (self->context, self->automation, range, shape,
                                                    self->context.beginEdit (TRANS ("Ready-made curves")));
                          }
                      });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (shapeButton));
}

void AutomationProperties::paint (juce::Graphics& g)
{
    const juce::Rectangle<int> area = getLocalBounds().reduced (kMargin).removeFromBottom (kHintHeight);
    g.setColour (findColour (themeTextDim));
    g.setFont (juce::FontOptions (12.0f));
    g.drawFittedText (TRANS ("Click to add a point, drag to move it, right click for more. The small rings bend the line."), area,
                      juce::Justification::centredLeft, 1, 0.8f);
}

void AutomationProperties::resized()
{
    juce::Rectangle<int> area = getLocalBounds().reduced (kMargin);
    juce::Rectangle<int> header = area.removeFromTop (kHeaderHeight);
    deleteButton.setBounds (header.removeFromRight (90));
    header.removeFromRight (kGap);
    shapeButton.setBounds (header.removeFromRight (150));
    header.removeFromRight (kGap);
    name.setBounds (header);
    area.removeFromBottom (kHintHeight);
    canvas->setBounds (area.withTrimmedTop (kGap).withTrimmedBottom (4));
}
} // namespace syntra
