#pragma once

#include "model/Model.h"

namespace syntra
{
inline const juce::String kRecordingsFolder{"Recordings"};
inline const juce::String kExportsFolder{"Exports"};

void setProjectFolders (const juce::StringArray& folders);
juce::File findMovedSound (const juce::File& file);
void relinkMovedSounds (Project& project);
} // namespace syntra
