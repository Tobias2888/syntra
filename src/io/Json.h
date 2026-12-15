#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
/** JSON text with at most 4 decimal places (avoids output like -16.899999999999999). */
inline juce::String toJson (const juce::var& v, bool pretty = true)
{
    return juce::JSON::toString (v, juce::JSON::FormatOptions{}
                                        .withSpacing (pretty ? juce::JSON::Spacing::multiLine : juce::JSON::Spacing::none)
                                        .withMaxDecimalPlaces (4));
}
} // namespace syntra
