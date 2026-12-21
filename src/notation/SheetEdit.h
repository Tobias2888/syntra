#pragma once

#include "model/Model.h"

#include <optional>
#include <vector>

namespace syntra
{
struct SheetLane
{
    NoteList list;
    int staff = 0;
    int voice = 0;
    bool isGrand = false;

    std::vector<Note> getNotes() const;
    std::vector<Note> getChordAt (juce::int64 start) const;
    bool contains (const Note& note) const;
};

struct SheetInput
{
    juce::int64 start = 0;
    juce::int64 length = kPpq;
    int key = 60;
    float velocity = 0.78f;
    std::optional<int> accidental = std::nullopt;
};

SheetLane getLane (const Note& note, bool isGrand);
void clearSpan (const SheetLane& lane, juce::Range<juce::int64> span, juce::UndoManager* undo, const std::vector<Note>& kept = {});
Note writeNote (const SheetLane& lane, const SheetInput& input, bool addsToChord, juce::UndoManager* undo);
void changeLength (const SheetLane& lane, juce::int64 start, juce::int64 length, juce::UndoManager* undo);
void extendToMeasure (Pattern pattern, juce::int64 end, juce::int64 measure, juce::UndoManager* undo);

bool moveChromatic (std::vector<Note>& notes, int semitones, int fifths, juce::UndoManager* undo);
bool moveDiatonic (std::vector<Note>& notes, int steps, int fifths, juce::UndoManager* undo);
void setAccidental (std::vector<Note>& notes, int alter, int fifths, juce::UndoManager* undo);
bool hasAccidental (const Note& note, int alter, int fifths);
bool tieToNext (const std::vector<Note>& notes, bool isGrand, juce::UndoManager* undo);
void moveToVoice (std::vector<Note>& notes, int voice, bool isGrand, juce::UndoManager* undo);

juce::ValueTree copySheetNotes (const std::vector<Note>& notes, juce::Range<juce::int64> span);
std::vector<Note> pasteSheetNotes (const SheetLane& lane, const juce::ValueTree& block, juce::int64 start, juce::UndoManager* undo);
juce::int64 getSheetBlockLength (const juce::ValueTree& block);
} // namespace syntra
