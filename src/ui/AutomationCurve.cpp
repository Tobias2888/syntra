#include "ui/AutomationCurve.h"

#include "ui/Controls.h"

#include <cmath>

namespace syntra
{
namespace
{
    constexpr float kPointRadius = 4.0f;
    constexpr float kBendRadius = 3.0f;
    constexpr float kPointReach = 8.0f;
    constexpr float kBendReach = 7.0f;
    constexpr float kLineReach = 5.0f;
    constexpr float kMoveThreshold = 4.0f;
    constexpr float kNarrowestBend = 24.0f;
    constexpr float kFlattestBend = 0.02f;
    constexpr float kSampleWidth = 1.5f;
    constexpr float kSnapSteps = 20.0f;
    constexpr float kTempoSnapSteps = 56.0f;

    float getTensionFor (float proportion)
    {
        const float limited = juce::jlimit (0.001f, 0.999f, proportion);
        const float tension = limited < 0.5f ? (-std::log2 (limited) - 1.0f) / 4.0f : (1.0f + std::log2 (1.0f - limited)) / 4.0f;
        return juce::jlimit (-1.0f, 1.0f, tension);
    }

    void startChange (UiContext& context) { context.beginEdit (TRANS ("Edit automation")); }
} // namespace

juce::Point<float> AutomationCurve::getPointPosition (const Automation& automation, const View& view, int index)
{
    const AutomationPoint point = automation.getPoints()[static_cast<size_t> (index)];
    return {view.getX (point.getTick()), view.getY (point.getValue())};
}

std::optional<juce::Point<float>> AutomationCurve::getBendPosition (const Automation& automation, const View& view, int index)
{
    const std::vector<AutomationPoint> points = automation.getPoints();
    if (index < 0 || index + 1 >= static_cast<int> (points.size()))
        return std::nullopt;

    const AutomationPoint& from = points[static_cast<size_t> (index)];
    const AutomationPoint& to = points[static_cast<size_t> (index) + 1];
    const bool bends =
        from.getShape() != "hold" && from.getShape() != "smooth" && std::abs (to.getValue() - from.getValue()) > kFlattestBend;
    if (!bends || view.getX (to.getTick()) - view.getX (from.getTick()) < kNarrowestBend)
        return std::nullopt;

    const double middle = static_cast<double> (from.getTick() + to.getTick()) * 0.5;
    return juce::Point<float> (view.getX (std::llround (middle)), view.getY (AutomationShapeCurve (automation).getValue (middle)));
}

AutomationCurve::Hit AutomationCurve::find (const Automation& automation, const View& view, juce::Point<float> position)
{
    if (!automation.isValid() || !view.area.expanded (view.overhang, 3.0f).contains (position))
        return {};

    const std::vector<AutomationPoint> points = automation.getPoints();
    Hit best;
    float bestDistance = kPointReach;
    for (int i = 0; i < static_cast<int> (points.size()); ++i)
    {
        const AutomationPoint& point = points[static_cast<size_t> (i)];
        const float distance = position.getDistanceFrom ({view.getX (point.getTick()), view.getY (point.getValue())});
        if (distance <= bestDistance)
        {
            best = {Hit::Kind::Point, i};
            bestDistance = distance;
        }
    }
    if (best)
        return best;

    const double tick = view.getTick (position.x);
    for (int i = 0; i + 1 < static_cast<int> (points.size()); ++i)
    {
        const bool inside = tick >= static_cast<double> (points[static_cast<size_t> (i)].getTick()) &&
                            tick < static_cast<double> (points[static_cast<size_t> (i) + 1].getTick());
        const std::optional<juce::Point<float>> bend = inside ? getBendPosition (automation, view, i) : std::nullopt;
        if (bend.has_value() && bend->getDistanceFrom (position) <= kBendReach)
            return {Hit::Kind::Bend, i};
    }

    const float y = view.getY (AutomationShapeCurve (automation).getValue (tick));
    return std::abs (y - position.y) <= kLineReach ? Hit{Hit::Kind::Line, -1} : Hit();
}

void AutomationCurve::paint (juce::Graphics& g, const Automation& automation, const View& view, juce::Colour colour, bool showsHandles,
                             const Hit& highlighted, const juce::Component& colours)
{
    const AutomationShapeCurve curve (automation);
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (view.area.expanded (view.overhang, 5.0f).getSmallestIntegerContainer());
    const juce::Rectangle<float> visible = view.area.getIntersection (g.getClipBounds().toFloat().expanded (4.0f, 100.0f));
    if (curve.isEmpty() || visible.isEmpty())
        return;

    juce::Path line;
    line.startNewSubPath (visible.getX(), view.getY (curve.getValue (view.getTick (visible.getX()))));
    for (float x = visible.getX() + kSampleWidth; x < visible.getRight(); x += kSampleWidth)
    {
        line.lineTo (x, view.getY (curve.getValue (view.getTick (x))));
    }
    line.lineTo (visible.getRight(), view.getY (curve.getValue (view.getTick (visible.getRight()) - 1.0)));

    juce::Path fill (line);
    fill.lineTo (visible.getRight(), view.area.getBottom());
    fill.lineTo (visible.getX(), view.area.getBottom());
    fill.closeSubPath();
    g.setColour (colour.withMultipliedAlpha (0.22f));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (1.6f));
    if (!showsHandles)
        return;

    const std::vector<AutomationPoint> points = automation.getPoints();
    const juce::Colour canvas = colours.findColour (themeCanvas);
    const juce::Colour text = colours.findColour (themeText);
    for (int i = 0; i < static_cast<int> (points.size()); ++i)
    {
        const AutomationPoint& point = points[static_cast<size_t> (i)];
        const bool lit = highlighted == Hit{Hit::Kind::Point, i};
        const float radius = kPointRadius + (lit ? 1.5f : 0.0f);
        const juce::Rectangle<float> dot =
            juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({view.getX (point.getTick()), view.getY (point.getValue())});
        if (dot.getRight() < visible.getX())
            continue;
        if (dot.getX() > visible.getRight())
            break;

        const std::optional<juce::Point<float>> bend = getBendPosition (automation, view, i);
        if (bend.has_value())
        {
            const bool bendLit = highlighted == Hit{Hit::Kind::Bend, i};
            const juce::Rectangle<float> ring =
                juce::Rectangle<float> (kBendRadius * 2.0f, kBendRadius * 2.0f).withCentre (*bend).expanded (bendLit ? 1.5f : 0.0f);
            g.setColour (canvas);
            g.fillEllipse (ring);
            g.setColour (bendLit ? text : colour);
            g.drawEllipse (ring, 1.2f);
        }
        g.setColour (lit ? text : colour.brighter (0.4f));
        g.fillEllipse (dot);
        g.setColour (canvas);
        g.drawEllipse (dot, 1.0f);
    }
}

void AutomationCurve::press (const Automation& target, const View& view, const Hit& hit, const juce::MouseEvent& event)
{
    if (hit.kind == Hit::Kind::Line)
    {
        addPoint (target, view, event);
        return;
    }

    startChange (context);
    automation = target;
    draggedHighest = view.highest;
    current = hit;
    start = event.position;
    last = event.position;
    if (hit.kind == Hit::Kind::Point)
    {
        const AutomationPoint point = automation.getPoints()[static_cast<size_t> (hit.index)];
        startTick = point.getTick();
        exactTick = static_cast<double> (startTick);
        exactValue = point.getValue();
    }
}

void AutomationCurve::addPoint (const Automation& target, const View& view, const juce::MouseEvent& event)
{
    startChange (context);
    automation = target;
    draggedHighest = view.highest;
    start = event.position;
    last = event.position;
    exactTick = juce::jmax (0.0, view.getTick (event.position.x));
    exactValue = view.getValue (event.position.y);
    startTick = std::llround (exactTick);
    const AutomationPoint added = automation.addPoint (startTick, exactValue, context.continueEdit());
    const std::vector<AutomationPoint> points = automation.getPoints();
    current = {Hit::Kind::Point, static_cast<int> (std::find (points.begin(), points.end(), added) - points.begin())};
}

float AutomationCurve::getHighest (const Automation& shown) const
{
    return isDragging() && shown == automation ? draggedHighest : getHighestShownValue (context, shown);
}

void AutomationCurve::drag (const View& view, juce::Point<float> position, const juce::ModifierKeys& mods)
{
    const std::vector<AutomationPoint> points = automation.isValid() ? automation.getPoints() : std::vector<AutomationPoint>();
    if (!juce::isPositiveAndBelow (current.index, static_cast<int> (points.size())))
        return;

    AutomationPoint point = points[static_cast<size_t> (current.index)];
    juce::UndoManager* undo = context.continueEdit();
    if (current.kind == Hit::Kind::Bend)
    {
        const float from = point.getValue();
        const float to = points[static_cast<size_t> (current.index) + 1].getValue();
        point.setTension (getTensionFor ((view.getValue (position.y) - from) / (to - from)), undo);
        return;
    }

    const juce::Point<float> delta = position - std::exchange (last, position);
    const double slow = mods.isShiftDown() ? static_cast<double> (kFineFactor) : 1.0;
    const float change = delta.y * static_cast<float> (slow) * view.highest / juce::jmax (1.0f, view.area.getHeight());
    const float snapSteps = isTempoTarget (automation.getTarget()) ? kTempoSnapSteps : kSnapSteps;
    exactValue = juce::jlimit (0.0f, view.highest, exactValue - change);
    exactTick += static_cast<double> (delta.x) * slow / view.pixelsPerTick;
    point.setValue (mods.isCommandDown() ? std::round (exactValue * snapSteps) / snapSteps : exactValue, undo);
    if (std::abs (position.x - start.x) < kMoveThreshold && point.getTick() == startTick)
        return;

    juce::int64 tick = std::llround (exactTick);
    if (!mods.isAltDown() && !mods.isShiftDown() && view.snapTicks > 0)
    {
        tick =
            std::llround (static_cast<double> (tick + view.origin) / static_cast<double> (view.snapTicks)) * view.snapTicks - view.origin;
    }
    const size_t index = static_cast<size_t> (current.index);
    const juce::int64 earliest = index > 0 ? points[index - 1].getTick() : 0;
    const juce::int64 latest = index + 1 < points.size() ? points[index + 1].getTick() : std::numeric_limits<juce::int64>::max();
    point.setTick (juce::jlimit (earliest, latest, tick), undo);
}

juce::String AutomationCurve::getText (const View& view) const
{
    const std::vector<AutomationPoint> points = automation.isValid() ? automation.getPoints() : std::vector<AutomationPoint>();
    if (!juce::isPositiveAndBelow (current.index, static_cast<int> (points.size())))
        return {};
    if (current.kind == Hit::Kind::Bend)
        return TRANS ("Curve");

    const AutomationPoint& point = points[static_cast<size_t> (current.index)];
    return formatTargetValue (context, automation.getTarget(), point.getValue()) + "   " +
           formatExactPosition (juce::jmax (static_cast<juce::int64> (0), point.getTick() + view.origin), context.getBarTicks(),
                                context.getBeatTicks());
}

void AutomationCurve::showMenu (const Automation& target, const Hit& hit, juce::Component& owner)
{
    const std::vector<AutomationPoint> points = target.getPoints();
    if (!juce::isPositiveAndBelow (hit.index, static_cast<int> (points.size())))
        return;

    const AutomationPoint chosen = points[static_cast<size_t> (hit.index)];
    const juce::Component::SafePointer<juce::Component> safe (&owner);
    const std::function<std::function<void()> (std::function<void (AutomationPoint, juce::UndoManager*)>)> edit =
        [safe, chosen, this] (std::function<void (AutomationPoint, juce::UndoManager*)> action)
    {
        return [safe, chosen, action, this]
        {
            if (safe != nullptr && chosen.getTree().getParent().isValid())
            {
                action (chosen, context.beginEdit (TRANS ("Edit automation")));
            }
        };
    };

    juce::PopupMenu menu;
    if (hit.kind == Hit::Kind::Point)
    {
        menu.addItem (TRANS ("Delete point"), points.size() > 1, false,
                      edit ([target] (AutomationPoint point, juce::UndoManager* undo) { Automation (target).removePoint (point, undo); }));
        menu.addSeparator();
    }
    if (hit.index + 1 < static_cast<int> (points.size()))
    {
        const std::array<std::pair<const char*, juce::String>, 3> shapes{{{"linear", TRANS ("Line to the next point")},
                                                                          {"smooth", TRANS ("Smooth to the next point")},
                                                                          {"hold", TRANS ("Jump at the next point")}}};
        for (const std::pair<const char*, juce::String>& shape : shapes)
        {
            menu.addItem (shape.second, true, chosen.getShape() == shape.first,
                          edit (
                              [id = juce::String (shape.first)] (AutomationPoint point, juce::UndoManager* undo)
                              {
                                  point.setShape (id, undo);
                                  point.setTension (0.0f, undo);
                              }));
        }
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}
} // namespace syntra
