#pragma once

#include "model/Model.h"
#include "ui/Scale.h"

#include <vector>

namespace syntra
{
struct KeyGuess
{
    Scale scale;
    bool isKnown = false;
};

void rememberKeys (const Project& project, const juce::String& channelId, const Scale& scale);
KeyGuess guessKey (const std::vector<Note>& notes, const Scale& channelScale);
int getKeyShift (int fromRoot, int toRoot);
int moveKey (int key, int shift);
void setWrittenKey (Note note, const Scale& scale, juce::UndoManager* undo);
} // namespace syntra
