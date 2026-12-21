#pragma once

#include "notation/Score.h"

namespace syntra
{
struct WrittenPart
{
    juce::String channelId;
    juce::String clef;
    std::optional<int> drumKey = std::nullopt;

    bool isDrums() const { return clef == "percussion"; }
};

struct WrittenScore
{
    Score score;
    std::vector<WrittenPart> parts;
    std::vector<Note> notes;
};

int getKeySignature (const Pattern& pattern);
juce::String getWrittenClef (const NoteList& list, const Channel& channel);
int getWrittenStaff (const Note& note, bool isGrand);
WrittenScore createWrittenScore (const Project& project, const Pattern& pattern, const juce::String& channelId = {});
void transposeForPlayers (const Project& project, bool isConcertPitch, WrittenScore& written);
Pattern joinPatterns (const Project& project);
} // namespace syntra
