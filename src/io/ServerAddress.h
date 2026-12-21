#pragma once

#include <juce_core/juce_core.h>

namespace syntra::io
{
inline const juce::String kServerVariable{"SYNTRA_SERVER"};
inline const juce::String kDefaultServer{"syntra.tobias.hofinga.at"};

juce::String createServerAddress (const juce::String& server);
const juce::String& getServerAddress();
} // namespace syntra::io
