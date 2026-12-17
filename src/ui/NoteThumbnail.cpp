#include "ui/NoteThumbnail.h"

#include "ui/NotePitches.h"

namespace syntra
{
namespace
{
    constexpr float kTallestNote = 6.0f;
    constexpr double kNarrowestRepeat = 2.0;

    NoteTrace traceRows (const std::vector<NoteList>& lists)
    {
        if (lists.size() == 1)
            return traceNotes (getSpans (lists.front().getNotes()));

        std::vector<NoteSpan> spans;
        int row = 64;
        for (const NoteList& list : lists)
        {
            for (NoteSpan span : getSpans (list.getNotes()))
            {
                if (!span.isSlide)
                {
                    span.key = row;
                    spans.push_back (span);
                }
            }
            --row;
        }
        return traceNotes (spans);
    }
} // namespace

void drawPatternNotes (juce::Graphics& g, const Pattern& pattern, juce::Rectangle<float> area, double pixelsPerTick, juce::int64 offset,
                       juce::Colour colour)
{
    if (!pattern.isValid() || area.isEmpty())
        return;

    std::vector<NoteList> lists = pattern.getNoteLists();
    lists.erase (std::remove_if (lists.begin(), lists.end(), [] (const NoteList& list) { return list.getNotes().empty(); }), lists.end());
    if (lists.empty())
        return;

    const NoteTrace trace = traceRows (lists);
    const juce::Range<float> keys = trace.getKeyRange();
    const float range = keys.getLength() + 1.0f;
    const float rowHeight = juce::jmin (area.getHeight() / range, kTallestNote);
    const float top = area.getCentreY() - rowHeight * range * 0.5f;
    const double repeatWidth = static_cast<double> (pattern.getLengthTicks()) * pixelsPerTick;
    const double right = static_cast<double> (area.getRight());
    double start = static_cast<double> (area.getX()) - static_cast<double> (offset % pattern.getLengthTicks()) * pixelsPerTick;
    do
    {
        NoteScale scale;
        scale.tickToX = [start, pixelsPerTick] (double tick) { return static_cast<float> (start + tick * pixelsPerTick); };
        scale.keyToY = [&keys, top, rowHeight] (float key) { return top + (keys.getEnd() - key + 0.5f) * rowHeight; };
        scale.thickness = juce::jmax (1.2f, rowHeight - 0.8f);
        const juce::Rectangle<float> repeat (static_cast<float> (start), area.getY(), static_cast<float> (repeatWidth), area.getHeight());
        paintNoteTrace (g, trace, scale, repeat.getIntersection (area), colour);
        start += repeatWidth;
    } while (repeatWidth >= kNarrowestRepeat && start < right - 0.5);
}
} // namespace syntra
