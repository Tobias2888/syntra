#include "notation/SheetEdit.h"

#include "model/SheetGrid.h"
#include "notation/KeySignatures.h"
#include "notation/WrittenScore.h"

#include <algorithm>
#include <set>

namespace syntra
{
namespace
{
    const juce::Identifier kBlock ("BLOCK");
    const juce::Identifier kBlockStart ("blockStart");
    const juce::Identifier kBlockLength ("blockLength");
    constexpr int kHighestKey = 127;

    juce::int64 getEnd (const Note& note) { return note.getStart() + note.getLength(); }

    bool isIn (const std::vector<Note>& notes, const Note& note) { return std::ranges::find (notes, note) != notes.end(); }

    SpelledKey getSpelling (const Note& note, int fifths)
    {
        const std::optional<int> alter = note.getAccidental();
        return alter.has_value() ? spellKey (note.getKey(), fifths, *alter) : spellKey (note.getKey(), fifths);
    }

    bool isFree (const std::vector<Note>& moving, const Note& note, int key)
    {
        for (const juce::ValueTree& other : note.getTree().getParent())
        {
            const Note each (other);
            const bool isSamePlace =
                each.getStart() == note.getStart() && each.getVoice() == note.getVoice() && each.getStaff() == note.getStaff();
            if (isSamePlace && each.getKey() == key && !isIn (moving, each))
                return false;
        }
        return true;
    }

    bool fitsAll (const std::vector<Note>& notes, const std::vector<int>& keys)
    {
        for (size_t i = 0; i < notes.size(); ++i)
        {
            if (!juce::isPositiveAndNotGreaterThan (keys[i], kHighestKey) || !isFree (notes, notes[i], keys[i]))
                return false;
        }
        return true;
    }
} // namespace

bool SheetLane::contains (const Note& note) const { return note.getVoice() == voice && getWrittenStaff (note, isGrand) == staff; }

std::vector<Note> SheetLane::getNotes() const
{
    std::vector<Note> notes = list.getNotes();
    std::erase_if (notes, [this] (const Note& note) { return !contains (note); });
    std::ranges::stable_sort (notes, {}, &Note::getStart);
    return notes;
}

std::vector<Note> SheetLane::getChordAt (juce::int64 start) const
{
    std::vector<Note> notes = getNotes();
    std::erase_if (notes, [start] (const Note& note) { return note.getStart() != start; });
    return notes;
}

SheetLane getLane (const Note& note, bool isGrand)
{
    return {NoteList (note.getTree().getParent()), getWrittenStaff (note, isGrand), note.getVoice(), isGrand};
}

void clearSpan (const SheetLane& lane, juce::Range<juce::int64> span, juce::UndoManager* undo, const std::vector<Note>& kept)
{
    NoteList list = lane.list;
    for (Note& note : lane.getNotes())
    {
        if (isIn (kept, note) || note.getStart() >= span.getEnd() || getEnd (note) <= span.getStart())
            continue;
        if (note.getStart() < span.getStart())
        {
            note.setLength (span.getStart() - note.getStart(), undo);
            continue;
        }

        list.removeNote (note, undo);
    }
}

Note writeNote (const SheetLane& lane, const SheetInput& input, bool addsToChord, juce::UndoManager* undo)
{
    const std::vector<Note> chord = addsToChord ? lane.getChordAt (input.start) : std::vector<Note>();
    const std::vector<Note>::const_iterator same = std::ranges::find (chord, input.key, &Note::getKey);
    if (same != chord.end())
        return *same;

    const juce::int64 length = chord.empty() ? input.length : chord.front().getLength();
    clearSpan (lane, {input.start, input.start + length}, undo, chord);

    NoteList list = lane.list;
    juce::ValueTree tree = Note::create (input.start, length, input.key, input.velocity);
    Note note (tree);
    if (lane.voice > 0)
    {
        note.setVoice (lane.voice, nullptr);
    }
    if (lane.isGrand)
    {
        note.setStaff (lane.staff, nullptr);
    }
    if (input.accidental.has_value())
    {
        note.setAccidental (input.accidental, nullptr);
    }
    list.getTree().appendChild (tree, undo);
    return note;
}

void changeLength (const SheetLane& lane, juce::int64 start, juce::int64 length, juce::UndoManager* undo)
{
    std::vector<Note> chord = lane.getChordAt (start);
    if (chord.empty())
        return;

    clearSpan (lane, {start, start + length}, undo, chord);
    for (Note& note : chord)
    {
        note.setLength (length, undo);
    }
}

void extendToMeasure (Pattern pattern, juce::int64 end, juce::int64 measure, juce::UndoManager* undo)
{
    if (end > pattern.getLengthTicks())
    {
        pattern.setLengthTicks ((end + measure - 1) / measure * measure, undo);
    }
}

bool moveChromatic (std::vector<Note>& notes, int semitones, int fifths, juce::UndoManager* undo)
{
    std::vector<int> keys;
    std::ranges::transform (notes, std::back_inserter (keys), [semitones] (const Note& note) { return note.getKey() + semitones; });
    if (!fitsAll (notes, keys))
        return false;

    for (size_t i = 0; i < notes.size(); ++i)
    {
        const SpelledKey automatic = spellKey (keys[i], fifths);
        const int direction = semitones > 0 ? 1 : -1;
        const bool isInKey = automatic.alter == getKeyAlter (automatic.step, fifths) || automatic.alter == 0;
        const bool keepsStep = semitones % 12 == 0;
        std::optional<int> alter = isInKey ? std::nullopt : std::optional<int> (direction);
        alter = keepsStep ? notes[i].getAccidental() : alter;
        notes[i].setKey (keys[i], undo);
        notes[i].setAccidental (alter, undo);
    }
    return true;
}

bool moveDiatonic (std::vector<Note>& notes, int steps, int fifths, juce::UndoManager* undo)
{
    std::vector<int> keys;
    std::vector<int> alters;
    for (const Note& note : notes)
    {
        const int diatonic = getDiatonic (getSpelling (note, fifths)) + steps;
        if (diatonic < 0)
            return false;

        alters.push_back (getKeyAlter (diatonic, fifths));
        keys.push_back (getNaturalKey (diatonic) + alters.back());
    }
    if (!fitsAll (notes, keys))
        return false;

    for (size_t i = 0; i < notes.size(); ++i)
    {
        notes[i].setKey (keys[i], undo);
        notes[i].setAccidental (alters[i], undo);
    }
    return true;
}

bool hasAccidental (const Note& note, int alter, int fifths)
{
    const SpelledKey spelled = getSpelling (note, fifths);
    return spelled.alter == alter && spelled.alter != getKeyAlter (spelled.step, fifths);
}

void setAccidental (std::vector<Note>& notes, int alter, int fifths, juce::UndoManager* undo)
{
    const bool removes = std::ranges::all_of (notes, [alter, fifths] (const Note& note) { return hasAccidental (note, alter, fifths); });
    for (Note& note : notes)
    {
        const int diatonic = getDiatonic (getSpelling (note, fifths));
        const int wanted = removes ? getKeyAlter (diatonic, fifths) : alter;
        const int key = getNaturalKey (diatonic) + wanted;
        if (!juce::isPositiveAndNotGreaterThan (key, kHighestKey) || !isFree ({note}, note, key))
            continue;

        note.setKey (key, undo);
        note.setAccidental (wanted, undo);
    }
}

bool tieToNext (const std::vector<Note>& notes, bool isGrand, juce::UndoManager* undo)
{
    bool isChanged = false;
    for (Note note : notes)
    {
        const SheetLane lane = getLane (note, isGrand);
        for (const Note& next : lane.getChordAt (getEnd (note)))
        {
            if (next.getKey() != note.getKey())
                continue;

            const juce::int64 length = note.getLength() + next.getLength();
            NoteList (lane.list).removeNote (next, undo);
            note.setLength (length, undo);
            isChanged = true;
            break;
        }
    }
    return isChanged;
}

void moveToVoice (std::vector<Note>& notes, int voice, bool isGrand, juce::UndoManager* undo)
{
    std::vector<Note> moved;
    for (Note& note : notes)
    {
        if (note.getVoice() == voice)
            continue;

        SheetLane lane = getLane (note, isGrand);
        lane.voice = voice;
        std::vector<Note> kept (moved);
        const std::vector<Note> chord = lane.getChordAt (note.getStart());
        const bool joins = !chord.empty() && chord.front().getLength() == note.getLength();
        if (joins)
        {
            kept.insert (kept.end(), chord.begin(), chord.end());
        }
        const std::vector<Note>::const_iterator same = std::ranges::find (chord, note.getKey(), &Note::getKey);
        if (joins && same != chord.end())
        {
            std::erase (kept, *same);
        }
        clearSpan (lane, {note.getStart(), getEnd (note)}, undo, kept);
        note.setVoice (voice, undo);
        moved.push_back (note);
    }
}

juce::ValueTree copySheetNotes (const std::vector<Note>& notes, juce::Range<juce::int64> span)
{
    juce::ValueTree block (kBlock, {{kBlockStart, span.getStart()}, {kBlockLength, span.getLength()}});
    for (const Note& note : notes)
    {
        block.appendChild (note.getTree().createCopy(), nullptr);
    }
    return block;
}

juce::int64 getSheetBlockLength (const juce::ValueTree& block)
{
    juce::int64 length = block[kBlockLength];
    for (const juce::ValueTree& child : block)
    {
        length = juce::jmax (length, getEnd (Note (child)) - static_cast<juce::int64> (block[kBlockStart]));
    }
    return length;
}

std::vector<Note> pasteSheetNotes (const SheetLane& lane, const juce::ValueTree& block, juce::int64 start, juce::UndoManager* undo)
{
    juce::ValueTree fitted (ids::NOTELIST);
    std::set<int> voices;
    std::set<int> staves;
    for (const juce::ValueTree& child : block)
    {
        const Note source (child);
        Note note (Note::create (source.getStart() - static_cast<juce::int64> (block[kBlockStart]) + start, source.getLength(),
                                 source.getKey(), source.getVelocity()));
        note.setAccidental (source.getAccidental(), nullptr);
        note.setVoice (source.getVoice(), nullptr);
        if (lane.isGrand)
        {
            note.setStaff (source.getStaff().value_or (lane.staff), nullptr);
        }
        voices.insert (note.getVoice());
        staves.insert (getWrittenStaff (note, lane.isGrand));
        fitted.appendChild (note.getTree(), nullptr);
    }
    fitToSheet (NoteList (fitted), nullptr);

    std::vector<Note> pasted;
    for (const Note& note : NoteList (fitted).getNotes())
    {
        pasted.emplace_back (note.getTree());
        if (voices.size() == 1)
        {
            pasted.back().setVoice (lane.voice, nullptr);
        }
        if (staves.size() == 1 && lane.isGrand)
        {
            pasted.back().setStaff (lane.staff, nullptr);
        }
    }
    std::set<std::pair<int, int>> lanes;
    for (const Note& note : pasted)
    {
        lanes.insert ({getWrittenStaff (note, lane.isGrand), note.getVoice()});
    }
    for (const auto& [staff, voice] : lanes)
    {
        clearSpan ({lane.list, staff, voice, lane.isGrand}, {start, start + getSheetBlockLength (block)}, undo);
    }
    fitted.removeAllChildren (nullptr);
    juce::ValueTree target = lane.list.getTree();
    for (const Note& note : pasted)
    {
        target.appendChild (note.getTree(), undo);
    }
    return pasted;
}
} // namespace syntra
