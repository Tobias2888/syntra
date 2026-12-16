#pragma once

#include "model/Model.h"

namespace syntra
{
/** A note setting that the piano roll's lane and the LFO edit, as a value from 0 to 1. */
enum class NoteLane
{
    Velocity,
    Pan,
    Release,
    FinePitch
};

juce::StringArray getNoteLaneNames();
float getLaneValue (const Note& note, NoteLane lane);
void setLaneValue (Note note, NoteLane lane, float value, juce::UndoManager* undo);
/** Pan and fine pitch have a middle (no change) at 0.5. */
bool hasCentre (NoteLane lane);
float getLaneDefault (NoteLane lane);
juce::String formatLaneValue (NoteLane lane, float value);

/** Colours notes can have. Index 0 means the channel's colour. */
inline constexpr int kNumNoteColours = 16;
juce::Colour getNoteColour (int index, juce::Colour channelColour);
} // namespace syntra
