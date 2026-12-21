#pragma once

#include "io/TransposingInstruments.h"
#include "notation/ScoreRhythm.h"

#include <memory>
#include <optional>

namespace syntra
{
struct SheetOptions
{
    bool isSong = true;
    juce::String patternId;
    juce::String channelId;
    juce::String title;
    bool isConcertPitch = false; // true: every part as it sounds (conductor's score), false: as its player reads it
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
    int fifths = 0;                            // key signature of this part (written key of transposing instruments)
    io::InstrumentTransposition transposition; // the staves hold written notes; not transposing at concert pitch
    std::vector<ScoreStaff> staves;
};

struct Score
{
    juce::String title;
    double bpm = 120.0;
    ScoreMeter meter;
    int fifths = 0;
    int numMeasures = 1;
    bool isWritten = false;
    std::vector<ScorePart> parts;

    int countStaves() const;
};

struct ScoreSymbol
{
    juce::String id;
    int part = 0;
    int staff = 0;
    int voice = 0;
    juce::int64 start = 0;
    juce::int64 ticks = 0;
    int note = -1;
    bool isWholeMeasure = false;

    bool isRest() const { return note < 0; }
};

struct DrumSign
{
    juce::String step;
    int octave;
    juce::String head;
};

DrumSign getDrumSign (int drumKey);
juce::Result createScore (Project& project, const SheetOptions& options, Score& score);
std::unique_ptr<juce::XmlElement> createScoreXml (const Score& score, std::vector<ScoreSymbol>* symbols = nullptr);
bool isDrumKit (const Channel& channel);
std::optional<int> findDrumKey (const Channel& channel);
juce::String chooseClef (const Channel& channel);
juce::Result exportSheetMusicXml (Project& project, const SheetOptions& options, const juce::File& file);
} // namespace syntra
