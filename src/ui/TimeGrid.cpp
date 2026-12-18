#include "ui/TimeGrid.h"

#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr double kMinimumLineGap = 7.0;
    constexpr double kMinimumLabelGap = 34.0;
    constexpr double kPageTurn = 0.95;
    constexpr double kFollowEdge = 0.85;
    constexpr double kLoopMargin = 0.05;
} // namespace

float TimeGrid::tickToX (juce::int64 tick) const { return static_cast<float> ((static_cast<double> (tick) - scrollTick) * pixelsPerTick); }

juce::int64 TimeGrid::xToTick (float x) const
{
    return juce::jmax (static_cast<juce::int64> (0), static_cast<juce::int64> (static_cast<double> (x) / pixelsPerTick + scrollTick));
}

juce::int64 TimeGrid::snapDown (juce::int64 tick) const { return tick - tick % snapTicks; }

juce::int64 TimeGrid::snapNearest (juce::int64 tick) const { return snapDown (tick + snapTicks / 2); }

juce::int64 TimeGrid::getNextLine (juce::int64 tick, int direction) const
{
    return direction > 0 ? snapDown (tick) + snapTicks : snapDown (juce::jmax (static_cast<juce::int64> (0), tick - 1));
}

float TimeGrid::lengthToWidth (juce::int64 ticks) const { return static_cast<float> (static_cast<double> (ticks) * pixelsPerTick); }

void TimeGrid::zoom (double factor, float anchorX, double minimum, double maximum)
{
    const double anchorTick = static_cast<double> (anchorX) / pixelsPerTick + scrollTick;
    pixelsPerTick = juce::jlimit (minimum, maximum, pixelsPerTick * factor);
    scrollTick = juce::jmax (0.0, anchorTick - static_cast<double> (anchorX) / pixelsPerTick);
}

bool TimeGrid::follow (FollowMode mode, double tick, float width, double endTick, juce::Range<double> loop)
{
    if (mode == FollowMode::Off || width <= 0.0f)
        return false;

    const double visible = static_cast<double> (width) / pixelsPerTick;
    const double offset = tick - scrollTick;
    double target = scrollTick;
    if (mode == FollowMode::Centre)
    {
        target = tick - visible * 0.5;
    }
    if (mode == FollowMode::Start)
    {
        target = tick - visible * (1.0 - kFollowEdge);
    }
    if (mode == FollowMode::Page && (offset < 0.0 || offset > visible * kPageTurn))
    {
        target = tick - visible * (1.0 - kPageTurn);
    }
    if (mode == FollowMode::Edge && (offset < 0.0 || offset > visible * kFollowEdge))
    {
        target = tick - visible * (offset < 0.0 ? 1.0 - kFollowEdge : kFollowEdge);
    }

    const bool isLooping = !loop.isEmpty() && tick >= loop.getStart() && tick <= loop.getEnd();
    if (isLooping && loop.getLength() <= visible)
    {
        target = juce::jmax (0.0, loop.getStart() + (loop.getLength() - visible) * 0.5);
    }
    else if (isLooping)
    {
        const double margin = juce::jmin (visible * kLoopMargin, loop.getStart());
        const double first = loop.getStart() - margin;
        target = juce::jlimit (first, juce::jmax (first, loop.getEnd() + visible * kLoopMargin - visible), target);
    }
    else
    {
        target = juce::jlimit (0.0, juce::jmax (0.0, endTick - visible), target);
    }
    target = std::round (target * pixelsPerTick) / pixelsPerTick;
    if (std::abs (target - scrollTick) * pixelsPerTick < 0.5)
        return false;

    scrollTick = target;
    return true;
}

void TimeGrid::drawLines (juce::Graphics& g, juce::Rectangle<int> area, const juce::Component& colours) const
{
    juce::int64 spacing = juce::jmax (snapTicks, static_cast<juce::int64> (60));
    while (static_cast<double> (spacing) * pixelsPerTick < kMinimumLineGap)
    {
        spacing = spacing < beatTicks ? juce::jmin (beatTicks, spacing * 2) : (spacing < barTicks ? barTicks : spacing * 2);
    }

    const bool isInsideBar = spacing < barTicks;
    if (!isInsideBar)
    {
        spacing = (spacing + barTicks - 1) / barTicks * barTicks;
    }

    const juce::int64 start = isInsideBar ? barTicks : spacing;
    juce::int64 tick = xToTick (0.0f) / start * start;
    const std::function<juce::int64 (juce::int64)> getNext = [this, isInsideBar, spacing] (juce::int64 current)
    { return isInsideBar ? juce::jmin (current + spacing, (current / barTicks + 1) * barTicks) : current + spacing; };
    for (; tickToX (tick) < static_cast<float> (area.getWidth()); tick = getNext (tick))
    {
        const float x = tickToX (tick);
        if (x < 0.0f)
            continue;

        const bool isBar = tick % barTicks == 0;
        const bool isBeat = tick % barTicks % beatTicks == 0;
        const juce::Colour strong = colours.findColour (themeGridStrong);
        g.setColour (isBar ? strong : (isBeat ? strong.withAlpha (0.5f) : colours.findColour (themeGrid)));
        g.drawVerticalLine (area.getX() + juce::roundToInt (x), static_cast<float> (area.getY()), static_cast<float> (area.getBottom()));
    }
}

void TimeGrid::drawRuler (juce::Graphics& g, juce::Rectangle<int> area, const juce::Component& colours) const
{
    g.setColour (colours.findColour (themePanelHeader));
    g.fillRect (area);

    juce::int64 spacing = barTicks;
    while (static_cast<double> (spacing) * pixelsPerTick < kMinimumLabelGap)
    {
        spacing *= 2;
    }

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (area);
    g.setFont (juce::FontOptions (11.0f));
    const juce::int64 first = xToTick (0.0f) / spacing * spacing;
    for (juce::int64 tick = first; tickToX (tick) < static_cast<float> (area.getWidth()); tick += spacing)
    {
        const int x = area.getX() + juce::roundToInt (tickToX (tick));
        if (x < area.getX())
            continue;

        g.setColour (colours.findColour (themeOutline));
        g.fillRect (x, area.getY() + 4, 1, area.getHeight() - 4);
        g.setColour (colours.findColour (themeTextDim));
        g.drawText (juce::String (tick / barTicks + 1), x + 4, area.getY(), 40, area.getHeight(), juce::Justification::centredLeft);
    }
}
} // namespace syntra
