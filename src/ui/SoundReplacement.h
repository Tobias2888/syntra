#pragma once

#include "ui/SoundEdits.h"
#include "ui/UiContext.h"

namespace syntra
{
bool hasEditableSound (const Channel& channel);
juce::File findSoundFile (UiContext& context, const SoundTarget& target);
int countOtherClips (const Project& project, const SoundTarget& target);
juce::Range<double> getClipSeconds (const Project& project, const Clip& clip);
juce::Result replaceSound (UiContext& context, const SoundTarget& target, const SoundDocument& sound, bool includesOtherClips);
} // namespace syntra
