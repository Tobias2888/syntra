#pragma once

#include <juce_core/juce_core.h>

#include <cmath>

namespace syntra
{
inline constexpr double kNoteSpeedSteps = 262144.0;

struct NoteStretch
{
    float speed = 1.0f;
    juce::uint8 mode = 0;
    juce::int8 pitch = 0;

    bool operator== (const NoteStretch& other) const noexcept
    {
        return juce::exactlyEqual (speed, other.speed) && mode == other.mode && pitch == other.pitch;
    }

    bool isChanged() const noexcept { return !(*this == NoteStretch()); }

    int getSpeedCode() const noexcept
    {
        const double code = (std::log2 ((double) speed) + 4.0) * kNoteSpeedSteps + 0.5;
        return (int) juce::jlimit (1.0, (double) ((1 << 21) - 1), code);
    }

    static double getSpeedFromCode (int code) noexcept { return code > 0 ? std::exp2 (code / kNoteSpeedSteps - 4.0) : 1.0; }

    static juce::uint8 getMode (const juce::String& name)
    {
        return name == "stretch" ? 1 : (name == "transient" ? 2 : (name == "speech" ? 3 : 0));
    }

    const char* getAlgorithm() const noexcept { return mode == 1 ? "stretch" : (mode == 2 ? "transient" : (mode == 3 ? "speech" : "")); }
};
} // namespace syntra
