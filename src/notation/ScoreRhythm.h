#pragma once

#include "model/Model.h"

#include <array>
#include <map>
#include <set>
#include <vector>

namespace syntra
{
struct ScoreNote
{
    juce::int64 start = 0;
    juce::int64 end = 0;
    int key = 60;
    float velocity = 0.8f;
};

struct ScoreChord
{
    juce::int64 start = 0;
    juce::int64 end = 0;
    std::vector<int> keys;
    float velocity = 0.8f;
    std::map<int, int> alters = {};
    std::map<int, int> sources = {};
    std::set<int> tiedBefore = {};
    std::set<int> tiedAfter = {};
};

using ScoreVoice = std::vector<ScoreChord>;

struct ScoreMeter
{
    int beats = 4;
    int beatType = 4;

    bool isCompound() const { return beatType == 8 && beats % 3 == 0; }
    juce::int64 getBeat() const { return isCompound() ? kPpq * 3 / 2 : juce::jmin<juce::int64> (kPpq, kPpq * 4 / beatType); }
    juce::int64 getMeasure() const { return static_cast<juce::int64> (kPpq) * 4 * beats / beatType; }
};

struct NoteValue
{
    juce::int64 ticks = 0;
    const char* type = "quarter";
    bool isDotted = false;
    int numBeams = 0;
};

struct TripletSpan
{
    juce::int64 start = 0;
    juce::int64 end = 0;
};

juce::int64 findGrid (const std::vector<ScoreNote>& notes);
std::vector<ScoreNote> quantize (std::vector<ScoreNote> notes, juce::int64 songEnd);
std::vector<ScoreVoice> createVoices (const std::vector<ScoreNote>& notes, juce::int64 beat);
ScoreVoice createDrumVoice (const std::vector<ScoreNote>& notes, juce::int64 beat);
std::vector<NoteValue> splitDuration (juce::int64 start, juce::int64 end, const ScoreMeter& meter, bool isRest);
std::vector<TripletSpan> findTriplets (const std::set<juce::int64>& ticks, const ScoreMeter& meter);
std::vector<NoteValue> splitTripletDuration (juce::int64 length);
} // namespace syntra
