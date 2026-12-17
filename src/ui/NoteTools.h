#pragma once

#include "model/Model.h"

#include <vector>

namespace syntra
{
std::vector<Note> sliceNotes (NoteList list, const std::vector<Note>& notes, juce::int64 tick, juce::UndoManager* undo);
void chopNotes (NoteList list, const std::vector<Note>& notes, juce::int64 step, juce::UndoManager* undo);
void glueNotes (NoteList list, const std::vector<Note>& notes, juce::UndoManager* undo);
void quantiseNotes (const std::vector<Note>& notes, juce::int64 step, juce::UndoManager* undo);
void joinNotesToNext (const std::vector<Note>& notes, juce::UndoManager* undo);
void strumNotes (const std::vector<Note>& notes, juce::int64 spacing, juce::UndoManager* undo);
void humaniseNotes (const std::vector<Note>& notes, juce::Random& random, juce::UndoManager* undo);
} // namespace syntra
