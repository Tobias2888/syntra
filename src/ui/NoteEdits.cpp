#include "ui/NoteEdits.h"

#include <algorithm>
#include <map>

namespace syntra
{
namespace
{
    constexpr int kHumanTicks = 12;
    constexpr float kHumanVelocity = 0.08f;

    juce::int64 getEnd (const Note& note) { return note.getStart() + note.getLength(); }

    Note sliceNote (NoteList& list, Note note, juce::int64 tick, juce::UndoManager* undo)
    {
        if (note.isSlide() || tick <= note.getStart() || tick >= getEnd (note))
            return {};

        Note second (note.getTree().createCopy());
        second.setStart (tick, nullptr);
        second.setLength (getEnd (note) - tick, nullptr);
        list.getTree().appendChild (second.getTree(), undo);
        note.setLength (tick - note.getStart(), undo);
        return second;
    }

    std::vector<Note> getPlayedNotes (const std::vector<Note>& notes)
    {
        std::vector<Note> played;
        std::copy_if (notes.begin(), notes.end(), std::back_inserter (played), [] (const Note& note) { return !note.isSlide(); });
        std::stable_sort (played.begin(), played.end(), [] (const Note& a, const Note& b) { return a.getStart() < b.getStart(); });
        return played;
    }
} // namespace

std::vector<Note> sliceNotes (NoteList list, const std::vector<Note>& notes, juce::int64 tick, juce::UndoManager* undo)
{
    std::vector<Note> pieces;
    for (const Note& note : notes)
    {
        const Note second = sliceNote (list, note, tick, undo);
        if (second.isValid())
        {
            pieces.push_back (note);
            pieces.push_back (second);
        }
    }

    return pieces;
}

void chopNotes (NoteList list, const std::vector<Note>& notes, juce::int64 step, juce::UndoManager* undo)
{
    for (const Note& note : notes)
    {
        Note rest = note;
        while (rest.isValid())
        {
            rest = sliceNote (list, rest, (rest.getStart() / step + 1) * step, undo);
        }
    }
}

void glueNotes (NoteList list, const std::vector<Note>& notes, juce::UndoManager* undo)
{
    std::map<int, Note> lastOfKey;
    for (const Note& note : getPlayedNotes (notes))
    {
        const std::map<int, Note>::iterator last = lastOfKey.find (note.getKey());
        if (last == lastOfKey.end() || note.getStart() > getEnd (last->second))
        {
            lastOfKey[note.getKey()] = note;
            continue;
        }

        last->second.setLength (juce::jmax (getEnd (last->second), getEnd (note)) - last->second.getStart(), undo);
        list.removeNote (note, undo);
    }
}

void quantiseNotes (const std::vector<Note>& notes, juce::int64 step, juce::UndoManager* undo)
{
    for (Note note : notes)
    {
        note.setStart ((note.getStart() + step / 2) / step * step, undo);
    }
}

void joinNotesToNext (const std::vector<Note>& notes, juce::UndoManager* undo)
{
    const std::vector<Note> played = getPlayedNotes (notes);
    for (Note note : played)
    {
        const std::vector<Note>::const_iterator next = std::find_if (played.begin(), played.end(), [&note] (const Note& other)
                                                                     { return other.getStart() > note.getStart(); });
        if (next != played.end())
        {
            note.setLength (next->getStart() - note.getStart(), undo);
        }
    }
}

void strumNotes (const std::vector<Note>& notes, juce::int64 spacing, juce::UndoManager* undo)
{
    std::map<juce::int64, std::vector<Note>> chords;
    for (const Note& note : getPlayedNotes (notes))
    {
        chords[note.getStart()].push_back (note);
    }
    for (std::pair<const juce::int64, std::vector<Note>>& chord : chords)
    {
        std::stable_sort (chord.second.begin(), chord.second.end(), [] (const Note& a, const Note& b) { return a.getKey() < b.getKey(); });
        juce::int64 delay = 0;
        for (Note& note : chord.second)
        {
            const juce::int64 shift = juce::jmin (delay, note.getLength() - 1);
            note.setStart (note.getStart() + shift, undo);
            note.setLength (note.getLength() - shift, undo);
            delay += spacing;
        }
    }
}

void humaniseNotes (const std::vector<Note>& notes, juce::Random& random, juce::UndoManager* undo)
{
    for (Note note : notes)
    {
        const float change = (random.nextFloat() * 2.0f - 1.0f) * kHumanVelocity;
        note.setVelocity (juce::jlimit (0.05f, 1.0f, note.getVelocity() + change), undo);
        note.setStart (note.getStart() + random.nextInt (kHumanTicks * 2 + 1) - kHumanTicks, undo);
    }
}
} // namespace syntra
