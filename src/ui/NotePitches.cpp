#include "ui/NotePitches.h"

#include <algorithm>

namespace syntra
{
namespace
{
    constexpr float kUnheardAlpha = 0.5f;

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
    juce::Path line;
    line.startNewSubPath (getPosition (note.points.front()));
    for (size_t i = 1; i < note.points.size(); ++i)
    {
        line.lineTo (getPosition (note.points[i]));
    }

    juce::Path shape;
    juce::PathStrokeType (scale.thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt).createStrokedPath (shape, line);
    return shape;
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
