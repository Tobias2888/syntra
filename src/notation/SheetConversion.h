#pragma once

#include "model/Model.h"

namespace syntra
{
struct SheetConversion
{
    int numNotes = 0;
    int numMoved = 0;
    int numSlides = 0;
    int numDetuned = 0;
};

SheetConversion convertToSheet (Project& project, Pattern pattern, juce::UndoManager* undo);
SheetConversion previewSheetConversion (const Project& project, const Pattern& pattern);
void convertToPianoRoll (Pattern pattern, juce::UndoManager* undo);
} // namespace syntra
