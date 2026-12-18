#include "ui/GuideOverlay.h"

#include "ui/KeyCaps.h"

#include <array>

namespace syntra
{
namespace
{
    constexpr juce::uint32 kFadeMs = 260;
    constexpr juce::uint32 kMoveMs = 340;
    constexpr juce::uint32 kPopDelayMs = 180;
    constexpr juce::uint32 kPopMs = 300;
    constexpr juce::uint32 kPulseMs = 1100;
    constexpr int kNumPulses = 3;
    constexpr juce::uint32 kPraiseMs = 1000;
    constexpr float kShadeAlpha = 0.68f;
    constexpr float kSpotlightCorner = 8.0f;
    constexpr float kSpotlightMargin = 4.0f;
    constexpr float kPulseReach = 12.0f;
    constexpr float kMarkerRadius = 20.0f;
    constexpr float kMarkerDot = 5.0f;
    constexpr int kWidth = 372;
    constexpr int kMargin = 16;
    constexpr int kPadding = 18;
    constexpr int kKeyRowHeight = 32;
    constexpr int kButtonHeight = 30;
    constexpr int kTitleHeight = 26;
    constexpr int kDistance = 2;
    constexpr int kScreenEdge = 4;
    constexpr float kArrowSize = 9.0f;

    float getProgress (juce::uint32 start, juce::uint32 duration)
    {
        const juce::uint32 now = juce::Time::getMillisecondCounter();
        return now <= start ? 0.0f : juce::jmin (1.0f, static_cast<float> (now - start) / static_cast<float> (duration));
    }

    float easeInOut (float progress) { return progress * progress * (3.0f - 2.0f * progress); }

    float easeOutBack (float progress)
    {
        const float rest = progress - 1.0f;
        return 1.0f + 2.4f * rest * rest * rest + 1.4f * rest * rest;
    }

    juce::Rectangle<float> interpolate (juce::Rectangle<float> from, juce::Rectangle<float> to, float progress)
    {
        const auto mix = [progress] (float a, float b) { return a + (b - a) * progress; };
        return {mix (from.getX(), to.getX()), mix (from.getY(), to.getY()), mix (from.getWidth(), to.getWidth()),
                mix (from.getHeight(), to.getHeight())};
    }
} // namespace

class GuideOverlay::Bubble final : public juce::Component
{
public:
    enum class Side
    {
        None,
        Left,
        Right,
        Top,
        Bottom
    };

    Bubble() : skipButton (TRANS ("Skip")), backButton (TRANS ("Back")), nextButton (TRANS ("Next"))
    {
        skipButton.setTooltip (TRANS ("Ends the guide. You can start it again in the Help menu."));
        for (juce::TextButton* button : std::initializer_list<juce::TextButton*>{&skipButton, &backButton, &nextButton})
        {
            button->setWantsKeyboardFocus (false);
            button->setMouseClickGrabsKeyboardFocus (false);
            addAndMakeVisible (*button);
        }
    }

    void show (const GuideStep& newStep, int newIndex, int newCount, bool showsNext)
    {
        step = &newStep;
        index = newIndex;
        count = newCount;
        done = false;
        const bool isLast = index == count - 1;
        nextButton.setButtonText (isLast ? TRANS ("Start making music") : TRANS ("Next"));
        nextButton.setVisible (showsNext);
        backButton.setVisible (index > 0);
        skipButton.setVisible (!isLast);
        updateText();
        setSize (kWidth + kMargin * 2, getContentHeight() + kMargin * 2);
        resized();
        repaint();
    }

    void showDone()
    {
        done = true;
        repaint();
    }

    void pointTo (Side newSide, float newPosition)
    {
        side = newSide;
        arrowPosition = newPosition;
        repaint();
    }

    void lookAndFeelChanged() override { updateText(); }

    void paint (juce::Graphics& g) override
    {
        const juce::Rectangle<float> body = getLocalBounds().reduced (kMargin).toFloat();
        juce::Path shape;
        shape.addRoundedRectangle (body, 10.0f);
        addArrow (shape, body);
        juce::DropShadow (juce::Colours::black.withAlpha (0.55f), 14, {0, 4}).drawForPath (g, shape);
        g.setColour (findColour (themePanelHeader));
        g.fillPath (shape);
        g.setColour (findColour (themeAccent));
        g.strokePath (shape, juce::PathStrokeType (1.5f));

        juce::Rectangle<int> area = getLocalBounds().reduced (kMargin + kPadding);
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        g.drawText (step->title, area.removeFromTop (kTitleHeight), juce::Justification::centredLeft);
        area.removeFromTop (6);
        text.draw (g, area.removeFromTop (juce::roundToInt (std::ceil (text.getHeight()))).toFloat());
        if (!step->keys.empty())
        {
            area.removeFromTop (10);
        }
        paintKeys (g, area.removeFromTop (static_cast<int> (step->keys.size()) * kKeyRowHeight));
        if (step->task.isNotEmpty())
        {
            area.removeFromTop (12);
            paintTask (g, area.removeFromTop (getTaskHeight()).toFloat());
        }

        g.setColour (findColour (themeTextDim));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String (index + 1) + " / " + juce::String (count), progressArea, juce::Justification::centred);
    }

    void resized() override
    {
        juce::Rectangle<int> row = getLocalBounds().reduced (kMargin + kPadding).removeFromBottom (kButtonHeight);
        if (nextButton.isVisible())
        {
            nextButton.setBounds (row.removeFromRight (getButtonWidth (nextButton)));
            row.removeFromRight (8);
        }
        if (backButton.isVisible())
        {
            backButton.setBounds (row.removeFromRight (getButtonWidth (backButton)));
        }
        if (skipButton.isVisible())
        {
            skipButton.setBounds (row.removeFromLeft (getButtonWidth (skipButton)));
        }
        progressArea = row;
    }

    juce::TextButton skipButton;
    juce::TextButton backButton;
    PrimaryButton nextButton;

private:
    static constexpr int kTextWidth = kWidth - kPadding * 2;
    static constexpr int kTaskPadding = 10;

    static int getButtonWidth (const juce::TextButton& button)
    {
        return juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (13.0f), button.getButtonText()) + 30;
    }

    juce::TextLayout createLayout (const juce::String& content, const juce::Font& font, int width) const
    {
        juce::AttributedString attributed;
        attributed.setWordWrap (juce::AttributedString::byWord);
        attributed.setLineSpacing (3.0f);
        attributed.append (content, font, findColour (themeText));
        juce::TextLayout layout;
        layout.createLayout (attributed, static_cast<float> (width));
        return layout;
    }

    void updateText()
    {
        if (step == nullptr)
            return;

        text = createLayout (step->text, juce::FontOptions (14.5f), kTextWidth);
        task = createLayout (step->task, juce::FontOptions (14.5f, juce::Font::bold), kTextWidth - kTaskPadding * 2);
        repaint();
    }

    int getTaskHeight() const { return juce::roundToInt (std::ceil (task.getHeight())) + kTaskPadding * 2; }

    int getContentHeight() const
    {
        const int keys = step->keys.empty() ? 0 : 10 + static_cast<int> (step->keys.size()) * kKeyRowHeight;
        const int taskHeight = step->task.isEmpty() ? 0 : 12 + getTaskHeight();
        return kPadding * 2 + kTitleHeight + 6 + juce::roundToInt (std::ceil (text.getHeight())) + keys + taskHeight + 18 + kButtonHeight;
    }

    void paintKeys (juce::Graphics& g, juce::Rectangle<int> area) const
    {
        float column = 0.0f;
        for (const GuideStep::Key& key : step->keys)
        {
            column = juce::jmax (column, getKeyCapsWidth (key.keys));
        }
        for (const GuideStep::Key& key : step->keys)
        {
            const juce::Rectangle<float> row = area.removeFromTop (kKeyRowHeight).toFloat();
            paintKeyCaps (g, {row.getX(), row.getCentreY()}, key.keys, *this);
            g.setColour (findColour (themeTextDim));
            g.setFont (juce::FontOptions (14.0f));
            g.drawText (key.label, row.withTrimmedLeft (column + 12.0f), juce::Justification::centredLeft);
        }
    }

    void paintTask (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const juce::Colour colour = findColour (done ? themeMeter : themeAccent);
        g.setColour (colour.withAlpha (0.16f));
        g.fillRoundedRectangle (area, 6.0f);
        g.setColour (colour);
        g.drawRoundedRectangle (area.reduced (0.5f), 6.0f, 1.2f);
        if (!done)
        {
            task.draw (g, area.reduced (static_cast<float> (kTaskPadding)));
            return;
        }

        const juce::Point<float> centre (area.getX() + 22.0f, area.getCentreY());
        juce::Path tick;
        tick.startNewSubPath (centre.translated (-7.0f, 0.5f));
        tick.lineTo (centre.translated (-2.0f, 5.5f));
        tick.lineTo (centre.translated (7.0f, -5.5f));
        g.strokePath (tick, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (findColour (themeText));
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText (TRANS ("Well done!"), area.withTrimmedLeft (42.0f), juce::Justification::centredLeft);
    }

    void addArrow (juce::Path& shape, juce::Rectangle<float> body) const
    {
        const float x = juce::jlimit (body.getX() + 22.0f, body.getRight() - 22.0f, arrowPosition);
        const float y = juce::jlimit (body.getY() + 22.0f, body.getBottom() - 22.0f, arrowPosition);
        switch (side)
        {
        case Side::None:
            return;
        case Side::Left:
            shape.addTriangle (body.getX() - kArrowSize, y, body.getX() + 1.0f, y - kArrowSize, body.getX() + 1.0f, y + kArrowSize);
            return;
        case Side::Right:
            shape.addTriangle (body.getRight() + kArrowSize, y, body.getRight() - 1.0f, y + kArrowSize, body.getRight() - 1.0f,
                               y - kArrowSize);
            return;
        case Side::Top:
            shape.addTriangle (x, body.getY() - kArrowSize, x + kArrowSize, body.getY() + 1.0f, x - kArrowSize, body.getY() + 1.0f);
            return;
        case Side::Bottom:
            shape.addTriangle (x, body.getBottom() + kArrowSize, x - kArrowSize, body.getBottom() - 1.0f, x + kArrowSize,
                               body.getBottom() - 1.0f);
            return;
        }
    }

    const GuideStep* step = nullptr;
    int index = 0;
    int count = 0;
    bool done = false;
    Side side = Side::None;
    float arrowPosition = 0.0f;
    juce::TextLayout text;
    juce::TextLayout task;
    juce::Rectangle<int> progressArea;
};

GuideOverlay::GuideOverlay (std::vector<GuideStep> newSteps) : steps (std::move (newSteps)), bubble (std::make_unique<Bubble>())
{
    setWantsKeyboardFocus (true);
    addAndMakeVisible (*bubble);
    const juce::Component::SafePointer<GuideOverlay> self (this);
    const auto run = [self] (void (GuideOverlay::*action)())
    {
        juce::MessageManager::callAsync (
            [self, action]
            {
                if (self != nullptr)
                {
                    (self.getComponent()->*action)();
                }
            });
    };
    bubble->nextButton.onClick = [run] { run (&GuideOverlay::next); };
    bubble->backButton.onClick = [run] { run (&GuideOverlay::back); };
    bubble->skipButton.onClick = [run] { run (&GuideOverlay::finish); };
}

GuideOverlay::~GuideOverlay() { stopTimer(); }

void GuideOverlay::start()
{
    openedAt = juce::Time::getMillisecondCounter();
    showStep (0);
    startTimerHz (60);
}

void GuideOverlay::next()
{
    if (index + 1 >= static_cast<int> (steps.size()))
    {
        finish();
        return;
    }

    showStep (index + 1);
}

void GuideOverlay::back()
{
    if (index > 0)
    {
        showStep (index - 1);
    }
}

void GuideOverlay::finish()
{
    if (std::exchange (finished, true))
        return;

    stopTimer();
    leaveStep();
    juce::NullCheckedInvocation::invoke (onFinished);
}

void GuideOverlay::leaveStep()
{
    if (juce::isPositiveAndBelow (index, static_cast<int> (steps.size())))
    {
        juce::NullCheckedInvocation::invoke (getStep().leave);
    }
}

void GuideOverlay::showStep (int newIndex)
{
    if (finished || !juce::isPositiveAndBelow (newIndex, static_cast<int> (steps.size())))
        return;

    leaveStep();
    index = newIndex;
    const GuideStep& step = getStep();
    juce::NullCheckedInvocation::invoke (step.enter);
    wasDone = step.isDone != nullptr && step.isDone();
    needsTask = step.isDone != nullptr && !wasDone;
    doneAt = 0;
    stepStart = juce::Time::getMillisecondCounter();
    origin = spotlight;
    target = getTargetArea();
    bubble->show (step, index, static_cast<int> (steps.size()), !needsTask);
    bubble->setAlpha (0.0f);
    placeBubble();
    update();
}

juce::Rectangle<float> GuideOverlay::getTargetArea() const
{
    const juce::Rectangle<int> area = getStep().getArea != nullptr ? getStep().getArea() : juce::Rectangle<int>();
    return area.isEmpty() ? juce::Rectangle<float>()
                          : area.toFloat().expanded (kSpotlightMargin).getIntersection (getLocalBounds().toFloat());
}

juce::Rectangle<int> GuideOverlay::getBubbleArea() const { return bubble->getBounds().reduced (kMargin); }

void GuideOverlay::placeBubble()
{
    const juce::Rectangle<int> screen = getLocalBounds().reduced (kScreenEdge);
    const int width = bubble->getWidth();
    const int height = bubble->getHeight();
    if (target.isEmpty())
    {
        bubble->setCentrePosition (getLocalBounds().getCentre());
        bubble->pointTo (Bubble::Side::None, 0.0f);
        return;
    }

    const juce::Rectangle<int> area = target.getSmallestIntegerContainer().expanded (kDistance);
    const std::array<std::pair<Bubble::Side, int>, 4> room{{{Bubble::Side::Left, screen.getRight() - area.getRight() - width},
                                                            {Bubble::Side::Right, area.getX() - screen.getX() - width},
                                                            {Bubble::Side::Top, screen.getBottom() - area.getBottom() - height},
                                                            {Bubble::Side::Bottom, area.getY() - screen.getY() - height}}};
    const std::pair<Bubble::Side, int>* best = &room.front();
    for (const std::pair<Bubble::Side, int>& candidate : room)
    {
        best = candidate.second > best->second ? &candidate : best;
    }

    juce::Rectangle<int> placed (width, height);
    const Bubble::Side side = best->second >= 0 ? best->first : Bubble::Side::None;
    switch (side)
    {
    case Bubble::Side::Left:
        placed.setPosition (area.getRight(), area.getCentreY() - height / 2);
        break;
    case Bubble::Side::Right:
        placed.setPosition (area.getX() - width, area.getCentreY() - height / 2);
        break;
    case Bubble::Side::Top:
        placed.setPosition (area.getCentreX() - width / 2, area.getBottom());
        break;
    case Bubble::Side::Bottom:
        placed.setPosition (area.getCentreX() - width / 2, area.getY() - height);
        break;
    case Bubble::Side::None:
        placed.setPosition (area.getRight() - width, area.getBottom() - height);
        break;
    }

    bubble->setTransform ({});
    bubble->setBounds (placed.constrainedWithin (screen));
    const juce::Point<float> centre = target.getCentre() - bubble->getPosition().toFloat();
    const bool isBeside = side == Bubble::Side::Left || side == Bubble::Side::Right;
    bubble->pointTo (side, isBeside ? centre.y : centre.x);
}

void GuideOverlay::moveSpotlight()
{
    const juce::Rectangle<float> current = getTargetArea();
    if (current != target)
    {
        target = current;
        placeBubble();
    }

    const float progress = easeInOut (getProgress (stepStart, kMoveMs));
    const juce::Rectangle<float> to = target.isEmpty() ? getLocalBounds().toFloat().withSizeKeepingCentre (0.0f, 0.0f) : target;
    const juce::Rectangle<float> from = origin.isEmpty() ? to.withSizeKeepingCentre (to.getWidth() * 1.4f, to.getHeight() * 1.4f) : origin;
    const juce::Rectangle<float> moved = interpolate (from, to, progress);
    const juce::uint32 elapsed = juce::Time::getMillisecondCounter() - stepStart;
    const bool isPulsing = elapsed > kMoveMs && elapsed < kMoveMs + kPulseMs * kNumPulses;
    const float newPulse = isPulsing ? static_cast<float> ((elapsed - kMoveMs) % kPulseMs) / static_cast<float> (kPulseMs) : 1.0f;
    const float newShade = easeInOut (getProgress (openedAt, kFadeMs));
    if (!juce::exactlyEqual (newShade, shade))
    {
        repaint();
    }
    if (moved != spotlight)
    {
        repaint (spotlight.expanded (kPulseReach + 2.0f).getSmallestIntegerContainer());
        repaint (moved.expanded (kPulseReach + 2.0f).getSmallestIntegerContainer());
    }
    if (!juce::exactlyEqual (newPulse, pulse))
    {
        juce::RectangleList<int> ring (moved.expanded (kPulseReach + 2.0f).getSmallestIntegerContainer());
        ring.subtract (moved.reduced (kSpotlightCorner).getLargestIntegerWithin());
        for (const juce::Rectangle<int>& part : ring)
        {
            repaint (part);
        }
    }

    const juce::Rectangle<float> newMarker = progress >= 1.0f && doneAt == 0 ? getMarkerArea() : juce::Rectangle<float>();
    repaint (marker.getUnion (newMarker).getSmallestIntegerContainer());
    marker = newMarker;
    spotlight = moved;
    shade = newShade;
    pulse = newPulse;
}

juce::Rectangle<int> GuideOverlay::getFreeArea() const
{
    return getStep().getFreeArea != nullptr ? getStep().getFreeArea() : juce::Rectangle<int>();
}

juce::Rectangle<float> GuideOverlay::getMarkerArea() const
{
    const juce::Rectangle<int> area = getStep().getClickArea != nullptr ? getStep().getClickArea() : juce::Rectangle<int>();
    return area.isEmpty()
               ? juce::Rectangle<float>()
               : juce::Rectangle<float> (kMarkerRadius * 2.0f + 4.0f, kMarkerRadius * 2.0f + 4.0f).withCentre (area.toFloat().getCentre());
}

void GuideOverlay::paintMarker (juce::Graphics& g) const
{
    const float phase = static_cast<float> ((juce::Time::getMillisecondCounter() - stepStart) % kPulseMs) / static_cast<float> (kPulseMs);
    const juce::Point<float> centre = marker.getCentre();
    const float radius = kMarkerDot + (kMarkerRadius - kMarkerDot) * phase;
    g.setColour (findColour (themeAccent).withAlpha (1.0f - phase));
    g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), 2.5f);
    const juce::Rectangle<int> area = getStep().getClickArea();
    if (static_cast<float> (juce::jmin (area.getWidth(), area.getHeight())) < kMarkerRadius * 2.0f)
        return;

    g.setColour (findColour (themeAccent));
    g.fillEllipse (juce::Rectangle<float> (kMarkerDot * 2.0f, kMarkerDot * 2.0f).withCentre (centre));
    g.setColour (juce::Colours::white);
    g.drawEllipse (juce::Rectangle<float> (kMarkerDot * 2.0f, kMarkerDot * 2.0f).withCentre (centre), 1.5f);
}

void GuideOverlay::update()
{
    if (finished)
        return;

    const bool needsSpotlight = getStep().hasOwnFrame == nullptr || !getStep().hasOwnFrame();
    if (std::exchange (showsSpotlight, needsSpotlight) != needsSpotlight)
    {
        repaint();
    }

    const juce::Rectangle<int> newFreeArea = getFreeArea();
    if (newFreeArea != freeArea)
    {
        repaint (freeArea);
        repaint (newFreeArea);
        freeArea = newFreeArea;
    }

    moveSpotlight();
    const float popped = getProgress (stepStart + kPopDelayMs, kPopMs);
    const float scale = 0.86f + 0.14f * easeOutBack (popped);
    const juce::Point<float> centre = bubble->getBounds().toFloat().getCentre();
    bubble->setTransform (popped >= 1.0f ? juce::AffineTransform() : juce::AffineTransform::scale (scale, scale, centre.x, centre.y));
    bubble->setAlpha (juce::jmin (1.0f, popped * 2.0f));

    if (doneAt != 0)
    {
        if (juce::Time::getMillisecondCounter() - doneAt >= kPraiseMs)
        {
            next();
        }
        return;
    }

    const GuideStep& step = getStep();
    const bool isDone = step.isDone != nullptr && step.isDone();
    if (isDone && !wasDone)
    {
        if (!step.isPraised)
        {
            next();
            return;
        }

        doneAt = juce::jmax (1u, juce::Time::getMillisecondCounter());
        bubble->showDone();
    }
    wasDone = isDone;
}

void GuideOverlay::skipAnimations()
{
    const juce::uint32 longAgo = juce::Time::getMillisecondCounter() - kMoveMs - kPulseMs * kNumPulses - kPopMs;
    stepStart = longAgo;
    openedAt = longAgo;
    update();
}

void GuideOverlay::timerCallback()
{
    update();
    holdFocus();
}

void GuideOverlay::holdFocus()
{
    const juce::Component* window = getTopLevelComponent();
    const juce::ComponentPeer* peer = window != nullptr ? window->getPeer() : nullptr;
    const bool canFocus = !finished && peer != nullptr && peer->isFocused() && isShowing() && !isCurrentlyBlockedByAnotherModalComponent();
    if (canFocus && !hasKeyboardFocus (true) && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
    {
        grabKeyboardFocus();
    }
}

void GuideOverlay::paint (juce::Graphics& g)
{
    juce::Path dimmed;
    dimmed.setUsingNonZeroWinding (false);
    dimmed.addRectangle (getLocalBounds());
    const bool isLit = showsSpotlight && !spotlight.isEmpty();
    if (isLit)
    {
        dimmed.addRoundedRectangle (spotlight, kSpotlightCorner);
    }
    g.setColour (juce::Colours::black.withAlpha (kShadeAlpha * shade));
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.excludeClipRegion (freeArea);
        g.fillPath (dimmed);
    }
    if (!isLit)
        return;

    const juce::Colour accent = findColour (themeAccent);
    g.setColour (accent.withMultipliedAlpha (shade));
    g.drawRoundedRectangle (spotlight.reduced (1.0f), kSpotlightCorner, 2.0f);
    if (pulse < 1.0f)
    {
        g.setColour (accent.withAlpha ((1.0f - pulse) * 0.7f));
        g.drawRoundedRectangle (spotlight.expanded (pulse * kPulseReach), kSpotlightCorner + pulse * kPulseReach, 2.0f);
    }
    if (!marker.isEmpty())
    {
        paintMarker (g);
    }
}

void GuideOverlay::resized()
{
    if (index < 0 || finished)
        return;

    target = getTargetArea();
    origin = target;
    spotlight = target;
    placeBubble();
    repaint();
}

bool GuideOverlay::allowsClickAt (juce::Point<int> position) const
{
    if (index < 0 || finished || getBubbleArea().contains (position))
        return false;
    if (getFreeArea().contains (position))
        return true;
    if (doneAt != 0 || !getStep().allowsClicks)
        return false;

    return getStep().getClickArea != nullptr ? getStep().getClickArea().contains (position) : target.contains (position.toFloat());
}

bool GuideOverlay::hitTest (int x, int y) { return !allowsClickAt ({x, y}); }

bool GuideOverlay::keyPressed (const juce::KeyPress& key)
{
    if (index < 0 || finished)
        return true;
    if (doneAt == 0 && getStep().tryKey != nullptr && getStep().tryKey (key))
        return true;
    if (key == juce::KeyPress::escapeKey)
    {
        finish();
        return true;
    }
    if (key == juce::KeyPress::returnKey || key == juce::KeyPress::rightKey)
    {
        if (!isWaitingForTask())
        {
            next();
        }
        return true;
    }
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::backspaceKey)
    {
        back();
    }

    return true;
}
} // namespace syntra
