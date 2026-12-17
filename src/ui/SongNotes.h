#pragma once

#include "engine/EngineFacade.h"
#include "ui/NotePitches.h"

namespace syntra
{
struct SongNote
{
    HeardNote note;
    juce::Colour colour;
    int track = 0;
    juce::String channelId;
    bool isDrum = false;
};

std::vector<SongNote> collectSongNotes (const Project& project);

class SmoothTick
{
public:
    double update (const TransportState& transport);

private:
    double shown = 0.0;
    double lastMs = 0.0;
};
} // namespace syntra
