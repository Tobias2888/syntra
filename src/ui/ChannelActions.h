#pragma once

#include "model/Model.h"

namespace syntra
{
constexpr juce::int64 kStepTicks = kPpq / 4;
constexpr int kStepKey = 60;
constexpr float kStepVelocity = 0.78f;

void fillSteps (Pattern pattern, const juce::String& channelId, int every, int offset, juce::UndoManager* undo);
void randomiseSteps (Pattern pattern, const juce::String& channelId, juce::Random& random, juce::UndoManager* undo);
void rotateNotes (Pattern pattern, const juce::String& channelId, juce::int64 ticks, juce::UndoManager* undo);
juce::ValueTree copyNotes (Pattern pattern, const juce::String& channelId);
void pasteNotes (Pattern pattern, const juce::String& channelId, const juce::ValueTree& notes, juce::UndoManager* undo);
Channel cloneChannel (Project& project, const Channel& channel, juce::UndoManager* undo);
void moveChannel (Channel channel, int offset, juce::UndoManager* undo);
int findFreeInsert (const Project& project);
} // namespace syntra
