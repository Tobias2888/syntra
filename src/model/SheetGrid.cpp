#include "model/SheetGrid.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace syntra
{
namespace
{
    constexpr juce::int64 kStraight = kPpq / 4;
    constexpr juce::int64 kTriplet = kPpq / 3;

    juce::int64 snap (juce::int64 tick, juce::int64 grid) { return (tick + grid / 2) / grid * grid; }

    juce::int64 getDistance (const std::vector<const SheetNote*>& notes, juce::int64 grid)
    {
        juce::int64 distance = 0;
        for (const SheetNote* note : notes)
        {
            distance += std::abs (note->start - snap (note->start, grid));
        }
        return distance;
    }

    bool collides (const std::vector<const SheetNote*>& notes, juce::int64 grid)
    {
        std::set<std::tuple<int, int, juce::int64>> taken;
        return std::ranges::any_of (notes, [&taken, grid] (const SheetNote* note)
                                    { return !taken.insert ({note->lane, note->key, snap (note->start, grid)}).second; });
    }

    juce::int64 chooseGrid (const std::vector<const SheetNote*>& notes)
    {
        if (std::ranges::all_of (notes, [] (const SheetNote* note) { return isOnSheetGrid (note->start); }))
            return std::ranges::any_of (notes, [] (const SheetNote* note) { return isTripletTick (note->start); }) ? kTriplet : kStraight;
        if (getDistance (notes, kTriplet) * 3 < getDistance (notes, kStraight) * 2)
            return kTriplet;

        return collides (notes, kStraight) ? kSheetStep : kStraight;
    }
} // namespace

bool isOnSheetGrid (juce::int64 tick) { return tick % kSheetStep == 0 || tick % kSheetTripletStep == 0; }

bool isTripletTick (juce::int64 tick) { return tick % kSheetStep != 0 && tick % kSheetTripletStep == 0; }

void fitToSheet (std::vector<SheetNote>& notes)
{
    std::map<juce::int64, std::vector<const SheetNote*>> beats;
    for (const SheetNote& note : notes)
    {
        beats[note.start / kPpq].push_back (&note);
    }
    std::map<juce::int64, juce::int64> grids;
    for (const auto& [beat, inside] : beats)
    {
        grids[beat] = chooseGrid (inside);
    }
    const auto getGrid = [&grids] (juce::int64 tick)
    {
        const std::map<juce::int64, juce::int64>::const_iterator grid = grids.find (tick / kPpq);
        return grid != grids.end() ? grid->second : kStraight;
    };

    for (SheetNote& note : notes)
    {
        const juce::int64 startGrid = getGrid (note.start);
        const juce::int64 endGrid = getGrid (juce::jmax (note.start, note.end - 1));
        note.start = isOnSheetGrid (note.start) ? note.start : snap (note.start, startGrid);
        note.end = isOnSheetGrid (note.end) ? note.end : snap (note.end, endGrid);
        if (note.end <= note.start)
        {
            note.end = (note.start / startGrid + 1) * startGrid;
        }
    }

    std::vector<SheetNote*> ordered;
    for (SheetNote& note : notes)
    {
        ordered.push_back (&note);
    }
    std::ranges::stable_sort (ordered, {}, [] (const SheetNote* note) { return note->start; });
    std::map<std::pair<int, int>, SheetNote*> sounding;
    for (SheetNote* note : ordered)
    {
        SheetNote*& previous = sounding[{note->lane, note->key}];
        if (previous != nullptr && previous->start == note->start)
        {
            previous->end = juce::jmax (previous->end, note->end);
            note->isDropped = true;
            continue;
        }
        if (previous != nullptr)
        {
            previous->end = juce::jmin (previous->end, note->start);
        }
        previous = note;
    }
}

int fitToSheet (NoteList list, juce::UndoManager* undo)
{
    std::vector<Note> notes = list.getNotes();
    std::vector<SheetNote> fitted;
    for (const Note& note : notes)
    {
        fitted.push_back (
            {note.getStart(), note.getStart() + note.getLength(), note.getKey(), note.getVoice() + 2 * note.getStaff().value_or (0)});
    }
    fitToSheet (fitted);

    int numChanged = 0;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const juce::int64 length = fitted[i].end - fitted[i].start;
        if (fitted[i].isDropped)
        {
            list.removeNote (notes[i], undo);
            ++numChanged;
            continue;
        }
        if (notes[i].getStart() == fitted[i].start && notes[i].getLength() == length)
            continue;

        notes[i].setStart (fitted[i].start, undo);
        notes[i].setLength (length, undo);
        ++numChanged;
    }
    return numChanged;
}

void keepOnSheet (const Pattern& pattern, const NoteList& list, juce::UndoManager* undo)
{
    if (pattern.isSheetMusic() && list.isValid())
    {
        fitToSheet (list, undo);
    }
}
} // namespace syntra
