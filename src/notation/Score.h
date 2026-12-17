#pragma once

#include "notation/ScoreRhythm.h"

#include <memory>

namespace syntra
{
struct SheetOptions
{
    bool isSong = true;
    juce::String patternId;
    juce::String channelId;
    juce::String title;
};

struct ScoreStaff
{
    juce::String clef;
    std::vector<ScoreVoice> voices;
};

struct ScorePart
{
    juce::String name;
    bool isDrums = false;
    std::vector<ScoreStaff> staves;
};

struct Score
{
    juce::String title;
    double bpm = 120.0;
    ScoreMeter meter;
    int fifths = 0;
    int numMeasures = 1;
    std::vector<ScorePart> parts;

    int countStaves() const;
};

struct DrumSign
{
    juce::String step;
    int octave;
    juce::String head;
};

DrumSign getDrumSign (int drumKey);
juce::Result createScore (Project& project, const SheetOptions& options, Score& score);
std::unique_ptr<juce::XmlElement> createScoreXml (const Score& score);
juce::Result exportSheetMusicXml (Project& project, const SheetOptions& options, const juce::File& file);
} // namespace syntra
