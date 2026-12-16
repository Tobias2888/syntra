#include "ui/NoteLane.h"

namespace syntra
{
juce::StringArray getNoteLaneNames() { return {TRANS ("Velocity"), TRANS ("Panning"), TRANS ("Release"), TRANS ("Fine pitch")}; }

float getLaneValue (const Note& note, NoteLane lane)
{
    switch (lane)
    {
    case NoteLane::Velocity:
        return note.getVelocity();
    case NoteLane::Pan:
        return (note.getPan() + 1.0f) * 0.5f;
    case NoteLane::Release:
        return note.getRelease();
    case NoteLane::FinePitch:
        return (note.getFinePitch() + 100.0f) / 200.0f;
    }
    return 0.0f;
}

void setLaneValue (Note note, NoteLane lane, float value, juce::UndoManager* undo)
{
    value = juce::jlimit (0.0f, 1.0f, value);
    switch (lane)
    {
    case NoteLane::Velocity:
        note.setVelocity (juce::jmax (0.01f, value), undo);
        return;
    case NoteLane::Pan:
        note.setPan (value * 2.0f - 1.0f, undo);
        return;
    case NoteLane::Release:
        note.setRelease (value, undo);
        return;
    case NoteLane::FinePitch:
        note.setFinePitch (std::round (value * 200.0f - 100.0f), undo);
        return;
    }
}

bool hasCentre (NoteLane lane) { return lane == NoteLane::Pan || lane == NoteLane::FinePitch; }

float getLaneDefault (NoteLane lane) { return lane == NoteLane::Velocity ? 0.78f : 0.5f; }

juce::String formatLaneValue (NoteLane lane, float value)
{
    switch (lane)
    {
    case NoteLane::Velocity:
    case NoteLane::Release:
        return juce::String (value * 100.0f, 1) + "%";
    case NoteLane::Pan:
    {
        const int percent = juce::roundToInt (std::abs (value * 2.0f - 1.0f) * 100.0f);
        return percent == 0 ? TRANS ("Centre") : juce::String (percent) + "% " + (value < 0.5f ? TRANS ("left") : TRANS ("right"));
    }
    case NoteLane::FinePitch:
    {
        const int cents = juce::roundToInt (value * 200.0f - 100.0f);
        return (cents > 0 ? "+" : "") + juce::String (cents) + " " + TRANS ("cents");
    }
    }
    return {};
}

juce::Colour getNoteColour (int index, juce::Colour channelColour)
{
    if (index <= 0 || index >= kNumNoteColours)
        return channelColour;

    const float hue = static_cast<float> (index - 1) / static_cast<float> (kNumNoteColours - 1);
    return juce::Colour::fromHSV (hue, 0.55f, 0.85f, 1.0f);
}
} // namespace syntra
