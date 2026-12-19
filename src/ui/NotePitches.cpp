#include "ui/NotePitches.h"

#include <algorithm>
#include <cmath>

namespace syntra
{
namespace
{
    constexpr float kUnheardAlpha = 0.5f;
    constexpr float kLongestOvershoot = 1.5f;

    using Polygon = std::vector<juce::Point<float>>;

    juce::Point<float> extendEnd (juce::Point<float> end, juce::Point<float> before, float thickness)
    {
        const juce::Point<float> direction = end - before;
        const float length = direction.getDistanceFromOrigin();
        const float width = std::abs (direction.x);
        const float height = std::abs (direction.y);
        if (length <= 0.0f || height <= 0.0f)
            return end;

        const float longest = thickness * kLongestOvershoot;
        const float needed = thickness * 0.5f * height;
        const float overshoot = needed < longest * width ? needed / width : longest;
        return end + direction * (overshoot / length);
    }

    Polygon cutPolygon (const Polygon& polygon, const std::function<float (juce::Point<float>)>& getDepth)
    {
        Polygon result;
        for (size_t i = 0; i < polygon.size(); ++i)
        {
            const juce::Point<float> from = polygon[i];
            const juce::Point<float> to = polygon[(i + 1) % polygon.size()];
            const float fromDepth = getDepth (from);
            const float toDepth = getDepth (to);
            if (fromDepth >= 0.0f)
            {
                result.push_back (from);
            }
            if ((fromDepth >= 0.0f) != (toDepth >= 0.0f))
            {
                result.push_back (from + (to - from) * (fromDepth / (fromDepth - toDepth)));
            }
        }
        return result;
    }

    juce::Path cutPath (const juce::Path& path, juce::Rectangle<float> area)
    {
        std::vector<Polygon> polygons;
        juce::PathFlatteningIterator line (path);
        while (line.next())
        {
            if (polygons.empty() || line.subPathIndex == 0)
            {
                polygons.push_back ({});
            }
            polygons.back().push_back ({line.x1, line.y1});
        }

        juce::Path result;
        for (Polygon& polygon : polygons)
        {
            polygon = cutPolygon (polygon, [area] (juce::Point<float> point) { return point.x - area.getX(); });
            polygon = cutPolygon (polygon, [area] (juce::Point<float> point) { return area.getRight() - point.x; });
            polygon = cutPolygon (polygon, [area] (juce::Point<float> point) { return point.y - area.getY(); });
            polygon = cutPolygon (polygon, [area] (juce::Point<float> point) { return area.getBottom() - point.y; });
            if (polygon.size() < 3)
                continue;

            result.startNewSubPath (polygon.front());
            for (size_t i = 1; i < polygon.size(); ++i)
            {
                result.lineTo (polygon[i]);
            }
            result.closeSubPath();
        }
        return result;
    }

    void bendTowards (HeardNote& note, const NoteSpan& slide)
    {
        const double start = static_cast<double> (slide.start);
        const double end = static_cast<double> (juce::jmin (slide.end, note.span.end));
        const float from = note.getKeyAt (start);
        note.points.erase (
            std::remove_if (note.points.begin() + 1, note.points.end(), [start] (const PitchPoint& point) { return point.tick >= start; }),
            note.points.end());
        if (start > note.points.back().tick)
        {
            note.points.push_back ({start, from});
        }
        note.points.push_back ({juce::jmax (end, start + 1.0), static_cast<float> (slide.key)});
    }
} // namespace

float HeardNote::getKeyAt (double tick) const
{
    for (size_t i = 1; i < points.size(); ++i)
    {
        const PitchPoint& left = points[i - 1];
        const PitchPoint& right = points[i];
        if (tick >= right.tick)
            continue;
        if (tick <= left.tick)
            return left.key;

        return left.key + (right.key - left.key) * static_cast<float> ((tick - left.tick) / (right.tick - left.tick));
    }

    return points.empty() ? static_cast<float> (span.key) : points.back().key;
}

juce::Range<float> NoteTrace::getKeyRange() const
{
    float lowest = 127.0f;
    float highest = 0.0f;
    for (const HeardNote& note : heard)
    {
        for (const PitchPoint& point : note.points)
        {
            lowest = juce::jmin (lowest, point.key);
            highest = juce::jmax (highest, point.key);
        }
    }
    for (const NoteSpan& slide : unheardSlides)
    {
        lowest = juce::jmin (lowest, static_cast<float> (slide.key));
        highest = juce::jmax (highest, static_cast<float> (slide.key));
    }

    return lowest > highest ? juce::Range<float> (60.0f, 60.0f) : juce::Range<float> (lowest, highest);
}

NoteSpan getSpan (const Note& note)
{
    return {note.getStart(), note.getStart() + note.getLength(), note.getKey(), note.getVelocity(), note.isSlide()};
}

std::vector<NoteSpan> getSpans (const std::vector<Note>& notes)
{
    std::vector<NoteSpan> spans;
    spans.reserve (notes.size());
    std::transform (notes.begin(), notes.end(), std::back_inserter (spans), getSpan);
    return spans;
}

NoteTrace traceNotes (const std::vector<NoteSpan>& spans)
{
    NoteTrace trace;
    std::vector<NoteSpan> slides;
    for (const NoteSpan& span : spans)
    {
        if (span.isSlide)
        {
            slides.push_back (span);
            continue;
        }
        trace.heard.push_back ({span, {{static_cast<double> (span.start), static_cast<float> (span.key)}}});
    }

    std::stable_sort (slides.begin(), slides.end(), [] (const NoteSpan& a, const NoteSpan& b) { return a.start < b.start; });
    for (const NoteSpan& slide : slides)
    {
        bool isHeard = false;
        for (HeardNote& note : trace.heard)
        {
            if (slide.start < note.span.start || slide.start >= note.span.end)
                continue;

            bendTowards (note, slide);
            isHeard = true;
        }
        if (!isHeard)
        {
            trace.unheardSlides.push_back (slide);
        }
    }

    for (HeardNote& note : trace.heard)
    {
        const double end = static_cast<double> (note.span.end);
        if (note.points.back().tick < end)
        {
            note.points.push_back ({end, note.points.back().key});
        }
    }
    return trace;
}

juce::Path createPitchPath (const HeardNote& note, const NoteScale& scale)
{
    const auto getPosition = [&scale] (const PitchPoint& point)
    { return juce::Point<float> (scale.tickToX (point.tick), scale.keyToY (point.key)); };
    Polygon positions;
    std::transform (note.points.begin(), note.points.end(), std::back_inserter (positions), getPosition);
    if (positions.size() < 2)
        return {};

    const juce::Rectangle<float> covered =
        juce::Rectangle<float>::findAreaContainingPoints (positions.data(), static_cast<int> (positions.size()));
    positions.front() = extendEnd (positions.front(), positions[1], scale.thickness);
    positions.back() = extendEnd (positions.back(), positions[positions.size() - 2], scale.thickness);

    juce::Path line;
    line.startNewSubPath (positions.front());
    for (size_t i = 1; i < positions.size(); ++i)
    {
        line.lineTo (positions[i]);
    }

    juce::Path shape;
    juce::PathStrokeType (scale.thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt).createStrokedPath (shape, line);
    return cutPath (shape, covered.expanded (0.0f, scale.thickness * 0.5f));
}

void paintNoteTrace (juce::Graphics& g, const NoteTrace& trace, const NoteScale& scale, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto getBounds = [&scale] (const NoteSpan& span)
    {
        const float x = scale.tickToX (static_cast<double> (span.start));
        const float width = juce::jmax (scale.shortest, scale.tickToX (static_cast<double> (span.end)) - x - scale.gap);
        return juce::Rectangle<float> (x, scale.keyToY (static_cast<float> (span.key)) - scale.thickness * 0.5f, width, scale.thickness);
    };

    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (area.getSmallestIntegerContainer());
    g.setColour (colour);
    for (const HeardNote& note : trace.heard)
    {
        if (note.slides())
        {
            g.fillPath (createPitchPath (note, scale));
        }
        else
        {
            g.fillRect (getBounds (note.span).getIntersection (area));
        }
    }

    g.setColour (colour.withMultipliedAlpha (kUnheardAlpha));
    for (const NoteSpan& slide : trace.unheardSlides)
    {
        g.drawRect (getBounds (slide).getIntersection (area), 0.8f);
    }
}
} // namespace syntra
