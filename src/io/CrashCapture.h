#pragma once

#include <juce_core/juce_core.h>

namespace syntra::io
{
inline const juce::String kCrashFile{"crash.txt"};
inline const juce::String kCrashMarker{"== crash =="};

bool startCrashCapture (const juce::File& file);
void stopCrashCapture();
} // namespace syntra::io
