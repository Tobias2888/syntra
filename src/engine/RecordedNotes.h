#pragma once

#include "engine/EngineFacade.h"

namespace syntra
{
inline bool isInsideLoop (juce::int64 tick, const TransportState& transport, juce::int64 patternLength)
{
    const juce::int64 loopLength = transport.loopEnd - transport.loopStart;
    if (loopLength <= 0 || loopLength >= patternLength)
        return true;

    const juce::int64 offset = (((tick - transport.loopStart) % patternLength) + patternLength) % patternLength;
    return offset < loopLength;
}

inline juce::int64 quantizeRecorded (juce::int64 start, juce::int64 grid, const TransportState& transport, juce::int64 patternLength)
{
    if (grid <= 0)
        return start;

    const juce::int64 nearest = ((start + grid / 2) / grid * grid) % patternLength;
    if (!isInsideLoop (start, transport, patternLength) || isInsideLoop (nearest, transport, patternLength))
        return nearest;

    const juce::int64 earlier = start / grid * grid;
    return isInsideLoop (earlier, transport, patternLength) ? earlier : start;
}
} // namespace syntra
