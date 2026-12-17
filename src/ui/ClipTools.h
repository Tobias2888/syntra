#pragma once

#include "ui/UiContext.h"

namespace syntra
{
std::vector<Clip> sliceClips (UiContext& context, const std::vector<Clip>& clips, juce::int64 tick, juce::UndoManager* undo);
juce::int64 getSlippedOffset (UiContext& context, const Clip& clip, juce::int64 offset);
Clip findCrossfadePartner (UiContext& context, const Clip& clip);
void crossfadeClips (UiContext& context, Clip clip, Clip next, juce::UndoManager* undo);
} // namespace syntra
