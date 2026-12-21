#pragma once

#include "model/Model.h"

#include <vector>

namespace syntra
{
inline constexpr juce::int64 kSheetStep = kPpq / 8;
inline constexpr juce::int64 kSheetTripletStep = kPpq / 6;

struct SheetNote
{
    juce::int64 start = 0;
    juce::int64 end = 0;
    int key = 60;
    int lane = 0;
    bool isDropped = false;
};

bool isOnSheetGrid (juce::int64 tick);
bool isTripletTick (juce::int64 tick);
void fitToSheet (std::vector<SheetNote>& notes);
int fitToSheet (NoteList list, juce::UndoManager* undo);
void keepOnSheet (const Pattern& pattern, const NoteList& list, juce::UndoManager* undo);
} // namespace syntra
