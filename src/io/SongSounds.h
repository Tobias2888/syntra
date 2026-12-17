#pragma once

#include "model/Model.h"

namespace syntra::io
{
using SoundFinder = std::function<juce::File (const juce::File&)>;

juce::StringArray findSoundPaths (const Project& project);

void setSoundFolder (const juce::File& folder);
juce::File getSoundFolder();

void addSounds (juce::ZipFile::Builder& archive, const juce::StringArray& paths, const juce::File& previousSong, bool includesAll);
void restoreSounds (Project& project, juce::ZipFile& archive, const SoundFinder& findMoved);
} // namespace syntra::io
