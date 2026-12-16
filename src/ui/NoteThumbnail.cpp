#include "ui/NoteThumbnail.h"

namespace syntra
{
void drawPatternNotes (juce::Graphics& g, const Pattern& pattern, juce::Rectangle<float> area, double pixelsPerTick, juce::int64 offset,
                       juce::Colour colour)
{
    if (!pattern.isValid() || area.isEmpty())
        return;

    std::vector<std::pair<int, Note>> notes;
    int row = 0;
    int lowest = 127;
    int highest = 0;
    std::vector<NoteList> lists = pattern.getNoteLists();
    lists.erase (std::remove_if (lists.begin(), lists.end(), [] (const NoteList& list) { return list.getNotes().empty(); }), lists.end());
    const bool melodic = lists.size() == 1;
    for (const NoteList& list : lists)
    {
        for (const Note& note : list.getNotes())
        {
            const int value = melodic ? note.getKey() : 64 - row;
            lowest = juce::jmin (lowest, value);
            highest = juce::jmax (highest, value);
            notes.emplace_back (value, note);
        }
        ++row;
    }
    if (notes.empty())
        return;

    const float range = static_cast<float> (highest - lowest + 1);
    const float rowHeight = juce::jmin (area.getHeight() / range, 6.0f);
    const float top = area.getCentreY() - rowHeight * range * 0.5f;
    const double start = static_cast<double> (area.getX()) - static_cast<double> (offset) * pixelsPerTick;
    const float end = static_cast<float> (start + static_cast<double> (pattern.getLengthTicks()) * pixelsPerTick);
    const juce::Rectangle<float> visible = area.withRight (juce::jmin (area.getRight(), juce::jmax (area.getX(), end)));
    g.setColour (colour);
    for (const std::pair<int, Note>& item : notes)
    {
        const float x = static_cast<float> (start + static_cast<double> (item.second.getStart()) * pixelsPerTick);
        const float width = juce::jmax (1.5f, static_cast<float> (static_cast<double> (item.second.getLength()) * pixelsPerTick) - 0.5f);
        const float y = top + static_cast<float> (highest - item.first) * rowHeight;
        const juce::Rectangle<float> shape (x, y, width, juce::jmax (1.2f, rowHeight - 0.8f));
        g.fillRect (shape.getIntersection (visible));
    }
}
} // namespace syntra
