#include "notation/SheetGeometry.h"

#include <algorithm>
#include <limits>

namespace syntra
{
namespace
{
    constexpr float kStemDistance = 1000.0f;
    constexpr float kReach = 1.5f;
    constexpr float kFirstNoteGap = 1.6f;
    constexpr float kLastNoteGap = 1.0f;

    float getDistance (juce::Range<float> range, float value) { return std::abs (range.clipValue (value) - value); }
} // namespace

int SheetGeometry::getTopDiatonic (const juce::String& clef)
{
    if (clef == "bass")
        return 26;
    if (clef == "alto")
        return 32;

    return clef == "tenor" ? 30 : 38;
}

juce::String SheetGeometry::getClef (int part, int staff) const
{
    if (!juce::isPositiveAndBelow (part, static_cast<int> (clefs.size())))
        return "treble";

    const std::vector<juce::String>& staves = clefs[static_cast<size_t> (part)];
    return juce::isPositiveAndBelow (staff, static_cast<int> (staves.size())) ? staves[static_cast<size_t> (staff)] : staves.front();
}

void SheetGeometry::update (const WrittenScore& written, const std::vector<SheetPage>& pages, std::vector<ScoreSymbol> newSymbols)
{
    symbols = std::move (newSymbols);
    placed.clear();
    areas.clear();
    clefs.clear();
    elementSymbols.assign (pages.size(), {});
    anchors.assign (static_cast<size_t> (written.score.numMeasures), {});
    measureTicks = written.score.meter.getMeasure();

    std::vector<std::pair<int, int>> staffOwners;
    for (size_t part = 0; part < written.score.parts.size(); ++part)
    {
        clefs.emplace_back();
        for (const ScoreStaff& staff : written.score.parts[part].staves)
        {
            staffOwners.emplace_back (static_cast<int> (part), static_cast<int> (clefs.back().size()));
            clefs.back().push_back (staff.clef);
        }
    }

    std::map<juce::String, size_t> ids;
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        ids[symbols[i].id] = i;
    }
    for (size_t page = 0; page < pages.size(); ++page)
    {
        for (size_t i = 0; i < pages[page].elements.size(); ++i)
        {
            const SheetElement& element = pages[page].elements[i];
            const std::map<juce::String, size_t>::const_iterator symbol = ids.find (element.id);
            if (symbol == ids.end())
                continue;

            elementSymbols[page][static_cast<int> (i)] = symbol->second;
            placed[symbol->second] = {static_cast<int> (page), element.bounds, element.head};
        }
        for (const SheetStaff& staff : pages[page].staves)
        {
            const bool isKnown = juce::isPositiveAndBelow (staff.staff, static_cast<int> (staffOwners.size())) &&
                                 juce::isPositiveAndBelow (staff.measure, written.score.numMeasures);
            if (!isKnown || staff.lines.size() < 2)
                continue;

            const std::pair<int, int>& owner = staffOwners[static_cast<size_t> (staff.staff)];
            areas.push_back ({static_cast<int> (page), owner.first, owner.second, staff});
            spacing = staff.getSpacing();
        }
    }

    for (const auto& [index, place] : placed)
    {
        const ScoreSymbol& symbol = symbols[index];
        const size_t measure = static_cast<size_t> (symbol.start / measureTicks);
        if (symbol.isWholeMeasure || measure >= anchors.size())
            continue;

        const auto [anchor, isNew] = anchors[measure].emplace (symbol.start, place.head.getX());
        anchor->second = juce::jmin (anchor->second, place.head.getX());
    }
    for (const StaffArea& area : areas)
    {
        const size_t measure = static_cast<size_t> (area.lines.measure);
        const juce::int64 start = area.lines.measure * measureTicks;
        anchors[measure].emplace (start, area.lines.contentLeft + spacing * kFirstNoteGap);
        anchors[measure].emplace (start + measureTicks, area.lines.x.getEnd() - spacing * kLastNoteGap);
    }
}

std::optional<size_t> SheetGeometry::findSymbol (const SheetPlace& place) const
{
    std::optional<size_t> nearest;
    float shortest = std::numeric_limits<float>::max();
    for (const auto& [index, each] : placed)
    {
        const float reach = symbols[index].isRest() ? 0.4f : 0.25f;
        const bool isOnHead = each.head.expanded (spacing * reach).contains (place.position);
        if (each.page != place.page || (!isOnHead && !each.bounds.contains (place.position)))
            continue;

        const float distance = each.head.getCentre().getDistanceFrom (place.position) + (isOnHead ? 0.0f : kStemDistance);
        if (distance < shortest)
        {
            shortest = distance;
            nearest = index;
        }
    }
    return nearest;
}

std::vector<size_t> SheetGeometry::findSymbols (int page, juce::Rectangle<float> area) const
{
    std::vector<size_t> found;
    for (const auto& [index, each] : placed)
    {
        if (each.page == page && area.intersects (each.head))
        {
            found.push_back (index);
        }
    }
    return found;
}

std::optional<SheetSpot> SheetGeometry::findSpot (const SheetPlace& place, juce::int64 step) const
{
    const StaffArea* nearest = nullptr;
    float shortest = std::numeric_limits<float>::max();
    for (const StaffArea& area : areas)
    {
        if (area.page != place.page || !area.lines.x.contains (place.position.x))
            continue;

        const float distance = getDistance ({area.lines.getTop(), area.lines.getBottom()}, place.position.y);
        if (distance < shortest)
        {
            shortest = distance;
            nearest = &area;
        }
    }
    if (nearest == nullptr || shortest > nearest->lines.getSpacing() * 6.0f)
        return std::nullopt;

    const float half = nearest->lines.getSpacing() * 0.5f;
    SheetSpot spot{place.page, nearest->part, nearest->staff};
    spot.tick = getTick (*nearest, place.position.x, step);
    spot.line = juce::roundToInt ((place.position.y - nearest->lines.getTop()) / half);
    spot.x = getX (*nearest, spot.tick);
    spot.y = nearest->lines.getTop() + static_cast<float> (spot.line) * half;
    spot.spacing = nearest->lines.getSpacing();
    return spot;
}

float SheetGeometry::getX (const StaffArea& area, juce::int64 tick) const
{
    const std::map<juce::int64, float>& inside = anchors[static_cast<size_t> (area.lines.measure)];
    const std::map<juce::int64, float>::const_iterator next = inside.lower_bound (tick);
    if (next == inside.end())
        return area.lines.x.getEnd();
    if (next->first == tick || next == inside.begin())
        return next->second;

    const std::map<juce::int64, float>::const_iterator previous = std::prev (next);
    const float share = static_cast<float> (tick - previous->first) / static_cast<float> (next->first - previous->first);
    return previous->second + (next->second - previous->second) * share;
}

juce::int64 SheetGeometry::getTick (const StaffArea& area, float x, juce::int64 step) const
{
    const juce::int64 start = area.lines.measure * measureTicks;
    const juce::int64 end = start + measureTicks;
    std::vector<juce::int64> candidates;
    for (juce::int64 tick = start; tick < end; tick += step)
    {
        candidates.push_back (tick);
    }
    for (const auto& [tick, position] : anchors[static_cast<size_t> (area.lines.measure)])
    {
        if (tick < end)
        {
            candidates.push_back (tick);
        }
    }

    const float centre = x - spacing * 0.6f;
    return *std::ranges::min_element (candidates, {},
                                      [this, &area, centre] (juce::int64 tick) { return std::abs (getX (area, tick) - centre); });
}

std::optional<SheetCursor> SheetGeometry::findCursor (juce::int64 tick, std::optional<std::pair<int, int>> staff) const
{
    const int lastMeasure = static_cast<int> (anchors.size()) - 1;
    const int measure = juce::jmin (lastMeasure, static_cast<int> (juce::jmax<juce::int64> (0, tick) / measureTicks));
    std::optional<SheetCursor> cursor;
    for (const StaffArea& area : areas)
    {
        if (area.lines.measure != measure || (staff.has_value() && *staff != std::pair (area.part, area.staff)))
            continue;

        const juce::Range<float> range = juce::Range<float> (area.lines.getTop(), area.lines.getBottom()).expanded (spacing * kReach);
        cursor = SheetCursor{area.page, getX (area, tick), cursor.has_value() ? cursor->y.getUnionWith (range) : range};
    }
    return cursor;
}

std::optional<juce::Rectangle<float>> SheetGeometry::getBounds (size_t symbol) const
{
    const std::map<size_t, Placed>::const_iterator place = placed.find (symbol);
    return place != placed.end() ? std::optional<juce::Rectangle<float>> (place->second.bounds) : std::nullopt;
}

std::optional<int> SheetGeometry::getPage (size_t symbol) const
{
    const std::map<size_t, Placed>::const_iterator place = placed.find (symbol);
    return place != placed.end() ? std::optional<int> (place->second.page) : std::nullopt;
}

std::optional<size_t> SheetGeometry::findElementSymbol (int page, int element) const
{
    if (!juce::isPositiveAndBelow (page, static_cast<int> (elementSymbols.size())))
        return std::nullopt;

    const std::map<int, size_t>& known = elementSymbols[static_cast<size_t> (page)];
    const std::map<int, size_t>::const_iterator symbol = known.find (element);
    return symbol != known.end() ? std::optional<size_t> (symbol->second) : std::nullopt;
}
} // namespace syntra
