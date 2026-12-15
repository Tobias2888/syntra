#include "ui/LoopBar.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

namespace syntra
{
namespace
{
    constexpr float kEdgeDistance = 5.0f;
    constexpr juce::int64 kShortestLoop = 60;
} // namespace

LoopBar::LoopBar (UiContext& c, PlayMode m, const TimeGrid& g) : context (c), mode (m), grid (g) {}

juce::String LoopBar::getHint()
{
    return TRANS ("Drag to move the playhead. Right-drag or Ctrl+drag to loop a section, right-click to remove the loop.");
}

LoopBar::Edge LoopBar::findEdge (float x, juce::Rectangle<int> ruler) const
{
    const juce::Range<juce::int64> loop = context.getLoop (mode);
    if (loop.isEmpty())
        return Edge::None;

    const float left = static_cast<float> (ruler.getX());
    const float toStart = std::abs (left + grid.tickToX (loop.getStart()) - x);
    const float toEnd = std::abs (left + grid.tickToX (loop.getEnd()) - x);
    if (juce::jmin (toStart, toEnd) > kEdgeDistance)
        return Edge::None;

    return toStart < toEnd ? Edge::Start : Edge::End;
}

bool LoopBar::isOverEdge (const juce::MouseEvent& event, juce::Rectangle<int> ruler) const
{
    return ruler.contains (event.getPosition()) && findEdge (event.position.x, ruler) != Edge::None;
}

bool LoopBar::startDrag (const juce::MouseEvent& event, juce::Rectangle<int> ruler)
{
    if (!ruler.contains (event.getPosition()))
        return false;

    const bool creating = event.mods.isRightButtonDown() || event.mods.isCommandDown();
    edge = creating ? Edge::None : findEdge (event.position.x, ruler);
    if (!creating && edge == Edge::None)
        return false;

    original = context.getLoop (mode);
    anchor = grid.xToTick (event.position.x - static_cast<float> (ruler.getX()));
    return true;
}

void LoopBar::drag (const juce::MouseEvent& event, juce::Rectangle<int> ruler)
{
    if (!event.mouseWasDraggedSinceMouseDown())
        return;

    const bool free = event.mods.isAltDown();
    const float x = juce::jlimit (static_cast<float> (ruler.getX()), static_cast<float> (ruler.getRight()), event.position.x);
    const juce::int64 tick = grid.xToTick (x - static_cast<float> (ruler.getX()));
    const juce::int64 shortest = free ? kShortestLoop : grid.snapTicks;
    if (edge == Edge::None)
    {
        const juce::int64 first = juce::jmin (anchor, tick);
        const juce::int64 last = juce::jmax (anchor, tick);
        const juce::int64 start = free ? first : grid.snapDown (first);
        const juce::int64 end = free ? last : grid.snapDown (last + grid.snapTicks - 1);
        context.setLoop (mode, {start, juce::jmax (start + shortest, end)});
        return;
    }

    const juce::int64 target = free ? tick : grid.snapNearest (tick);
    if (edge == Edge::Start)
    {
        const juce::int64 latest = juce::jmax (static_cast<juce::int64> (0), original.getEnd() - shortest);
        context.setLoop (mode, {juce::jmin (target, latest), original.getEnd()});
        return;
    }

    context.setLoop (mode, {original.getStart(), juce::jmax (target, original.getStart() + shortest)});
}

void LoopBar::endDrag (const juce::MouseEvent& event)
{
    if (edge == Edge::None && !event.mouseWasDraggedSinceMouseDown())
    {
        context.setLoop (mode, {});
    }
    edge = Edge::None;
    context.moveToLoopStart (mode);
}

juce::String LoopBar::getText() const
{
    const juce::Range<juce::int64> loop = context.getLoop (mode);
    if (loop.isEmpty())
        return {};

    return formatExactPosition (loop.getStart(), grid.barTicks, grid.beatTicks) + " - " +
           formatExactPosition (loop.getEnd(), grid.barTicks, grid.beatTicks);
}

void LoopBar::paint (juce::Graphics& g, juce::Rectangle<int> ruler, juce::Rectangle<int> content, const juce::Component& colours) const
{
    const juce::Range<juce::int64> loop = context.getLoop (mode);
    if (loop.isEmpty())
        return;

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (ruler.getUnion (content));
    const float left = static_cast<float> (ruler.getX());
    const juce::Range<float> range (left + grid.tickToX (loop.getStart()), left + grid.tickToX (loop.getEnd()));
    const juce::Rectangle<float> bar = ruler.toFloat().withLeft (range.getStart()).withRight (range.getEnd());
    const juce::Rectangle<float> body = content.toFloat().withLeft (range.getStart()).withRight (range.getEnd());
    const juce::Colour colour = colours.findColour (themeWarning);
    g.setColour (colour.withAlpha (0.45f));
    g.fillRect (bar);
    g.setColour (colour.withAlpha (0.05f));
    g.fillRect (body);
    for (const float x : {range.getStart(), range.getEnd()})
    {
        g.setColour (colour);
        g.fillRect (x - 1.0f, bar.getY(), 2.0f, bar.getHeight());
        g.setColour (colour.withAlpha (0.4f));
        g.fillRect (x - 0.5f, body.getY(), 1.0f, body.getHeight());
    }
}
} // namespace syntra
