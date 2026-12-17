#pragma once

#include "model/Model.h"

#include <optional>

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
juce::ValueTree copyBlock (Pattern pattern, const juce::StringArray& channelIds, juce::int64 start, juce::int64 length);
void pasteBlock (Pattern pattern, const juce::StringArray& channelIds, juce::int64 start, const juce::ValueTree& block,
                 juce::UndoManager* undo);
void clearBlock (Pattern pattern, const juce::StringArray& channelIds, juce::int64 start, juce::int64 length, juce::UndoManager* undo);
void limitToSteps (juce::ValueTree blockRow, const std::vector<int>& steps);
std::optional<std::vector<int>> getStepLimit (const juce::ValueTree& blockRow);
juce::int64 getBlockLength (const juce::ValueTree& block);
juce::int64 findRepeatLength (const std::vector<Note>& notes, juce::int64 snap, juce::int64 beat, juce::int64 bar);
Channel cloneChannel (Project& project, const Channel& channel, juce::UndoManager* undo);
Pattern clonePattern (Project& project, const Pattern& pattern, juce::UndoManager* undo);
void moveChannel (Channel channel, int offset, juce::UndoManager* undo);
std::vector<Channel> getPatternChannels (const Project& project, const Pattern& pattern);
bool isInPattern (const Pattern& pattern, const juce::String& channelId);
bool isInOtherPattern (const Project& project, const Pattern& pattern, const juce::String& channelId);
void addToPattern (Pattern pattern, const juce::String& channelId, juce::UndoManager* undo);
void copyToPattern (const Pattern& source, const juce::String& sourceChannelId, Pattern target, const juce::String& targetChannelId,
                    juce::UndoManager* undo);
void removeFromPattern (Pattern pattern, const juce::String& channelId, juce::UndoManager* undo);
void placeChannel (const Project& project, const Pattern& pattern, const Channel& channel, int index, juce::UndoManager* undo);
void movePattern (Pattern pattern, int offset, juce::UndoManager* undo);
void moveListedPattern (const Project& project, const Pattern& pattern, int offset, juce::UndoManager* undo);
bool isListed (const Pattern& pattern);
void setListed (Pattern pattern, bool shouldBeListed, juce::UndoManager* undo);
std::vector<Pattern> getListedPatterns (const Project& project);
void removeUnusedPatterns (Project& project);
int getMoveOffset (int from, int insertionIndex);
int findFreeInsert (const Project& project);
} // namespace syntra
