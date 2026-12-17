#pragma once

#include "ui/UiContext.h"

namespace syntra
{
bool canJoinClips (UiContext& context, const std::vector<Clip>& clips);
Clip findJoinPartner (UiContext& context, const Clip& clip);
std::vector<Clip> joinClips (UiContext& context, const std::vector<Clip>& clips, juce::UndoManager* undo);
} // namespace syntra
