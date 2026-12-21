#include "notation/ScoreRhythm.h"

#include <algorithm>
#include <map>
#include <numeric>

namespace syntra
{
namespace
{
    constexpr juce::int64 kEighth = kPpq / 2;
    constexpr juce::int64 kSixteenth = kPpq / 4;
    constexpr juce::int64 kThirtySecond = kPpq / 8;
    constexpr juce::int64 kShortest = kPpq / 16;
    constexpr juce::int64 kHalf = kPpq * 2;
    constexpr juce::int64 kWhole = kPpq * 4;

    const std::vector<NoteValue> kValues{{kWhole, "whole", false, 0},       {kHalf * 3 / 2, "half", true, 0},
                                         {kHalf, "half", false, 0},         {kPpq * 3 / 2, "quarter", true, 0},
                                         {kPpq, "quarter", false, 0},       {kEighth * 3 / 2, "eighth", true, 1},
                                         {kEighth, "eighth", false, 1},     {kSixteenth * 3 / 2, "16th", true, 2},
                                         {kSixteenth, "16th", false, 2},    {kThirtySecond * 3 / 2, "32nd", true, 3},
                                         {kThirtySecond, "32nd", false, 3}, {kShortest, "64th", false, 4}};

    const NoteValue* findValue (juce::int64 ticks)
    {
        const std::vector<NoteValue>::const_iterator value = std::ranges::find (kValues, ticks, &NoteValue::ticks);
        return value != kValues.end() ? &*value : nullptr;
    }

    bool fitsIntoBeats (juce::int64 start, const NoteValue& value, bool isRest)
    {
        const juce::int64 end = start + value.ticks;
        if (value.isDotted)
        {
            const juce::int64 unit = value.ticks * 4 / 3;
            return !isRest && (start % unit == 0 || end % unit == 0);
        }
        if (start % value.ticks == 0)
            return true;
        if (isRest || start % (value.ticks / 2) != 0)
            return false;

        return value.ticks == kHalf || start / (value.ticks * 2) == (end - 1) / (value.ticks * 2);
    }

    bool fitsIntoCompoundBeats (juce::int64 start, const NoteValue& value)
    {
        const juce::int64 beat = kPpq * 3 / 2;
        const juce::int64 offset = start % beat;
        if (value.ticks >= beat)
            return offset == 0 && value.ticks % beat == 0;
        if (offset + value.ticks > beat)
            return false;
        if (value.ticks == kPpq)
            return offset % kEighth == 0;

        const juce::int64 unit = value.isDotted ? value.ticks * 4 / 3 : value.ticks;
        return offset % unit == 0 || (value.isDotted && (offset + value.ticks) % unit == 0);
    }

    juce::int64 findSplit (juce::int64 start, juce::int64 end, const ScoreMeter& meter)
    {
        const std::vector<juce::int64> grids =
            meter.isCompound() ? std::vector<juce::int64>{kPpq * 3, kPpq * 3 / 2, kEighth, kSixteenth, kThirtySecond, kShortest}
                               : std::vector<juce::int64>{kWhole, kHalf, kPpq, kEighth, kSixteenth, kThirtySecond, kShortest};
        for (const juce::int64 grid : grids)
        {
            const juce::int64 line = (start / grid + 1) * grid;
            if (line < end)
                return line;
        }
        return end;
    }

    void joinSimilarLengths (std::vector<ScoreNote>& notes)
    {
        std::ranges::sort (notes, std::ranges::greater(), &ScoreNote::end);
        juce::int64 longest = notes.front().end;
        for (ScoreNote& note : notes)
        {
            const bool isSimilar = longest - note.end <= kSixteenth || (note.end - note.start) * 2 >= longest - note.start;
            longest = isSimilar ? longest : note.end;
            note.end = longest;
        }
    }

    std::vector<ScoreChord> createChords (const std::vector<ScoreNote>& notes)
    {
        std::map<juce::int64, std::vector<ScoreNote>> starts;
        for (const ScoreNote& note : notes)
        {
            starts[note.start].push_back (note);
        }

        std::vector<ScoreChord> chords;
        for (std::pair<const juce::int64, std::vector<ScoreNote>>& entry : starts)
        {
            joinSimilarLengths (entry.second);
            for (const ScoreNote& note : entry.second)
            {
                if (chords.empty() || chords.back().start != note.start || chords.back().end != note.end)
                {
                    chords.push_back ({note.start, note.end, {}, note.velocity});
                }
                chords.back().velocity = juce::jmax (chords.back().velocity, note.velocity);
                if (std::ranges::find (chords.back().keys, note.key) == chords.back().keys.end())
                {
                    chords.back().keys.push_back (note.key);
                }
            }
            std::ranges::sort (chords.back().keys);
        }
        for (ScoreChord& chord : chords)
        {
            std::ranges::sort (chord.keys);
        }
        return chords;
    }

    std::vector<juce::int64> getStarts (const std::vector<ScoreChord>& chords)
    {
        std::vector<juce::int64> starts;
        for (const ScoreChord& chord : chords)
        {
            starts.push_back (chord.start);
        }
        return starts;
    }

    void trimLegato (std::vector<ScoreChord>& chords, juce::int64 beat)
    {
        const std::vector<juce::int64> starts = getStarts (chords);
        for (ScoreChord& chord : chords)
        {
            const juce::int64 earliest = juce::jmax (chord.start + 1, chord.end - kSixteenth);
            const std::vector<juce::int64>::const_iterator next = std::ranges::lower_bound (starts, earliest);
            if (chord.end % beat != 0 && next != starts.end() && *next < chord.end)
            {
                chord.end = *next;
            }
        }
    }

    void fillShortGaps (std::vector<ScoreChord>& chords, juce::int64 beat)
    {
        const std::vector<juce::int64> starts = getStarts (chords);
        for (ScoreChord& chord : chords)
        {
            const juce::int64 beatEnd = (chord.end + beat - 1) / beat * beat;
            const std::vector<juce::int64>::const_iterator next = std::ranges::lower_bound (starts, chord.end);
            const bool hasNext = next != starts.end();
            const juce::int64 gap = hasNext ? *next - chord.end : beat;
            if (gap < beat && gap <= chord.end - chord.start)
            {
                chord.end = *next;
                continue;
            }
            chord.end = hasNext ? juce::jmin (beatEnd, *next) : beatEnd;
        }
    }

    bool overlaps (const ScoreChord& a, const ScoreChord& b) { return a.start < b.end && b.start < a.end; }

    int getPitch (const ScoreChord& chord)
    {
        return std::accumulate (chord.keys.begin(), chord.keys.end(), 0) / static_cast<int> (chord.keys.size());
    }

    size_t choosePosition (const std::vector<ScoreChord>& chords, size_t index)
    {
        int numAbove = 0;
        int numBelow = 0;
        for (size_t i = 0; i < chords.size() && chords[i].start < chords[index].end; ++i)
        {
            if (i == index || !overlaps (chords[i], chords[index]))
                continue;

            const bool isAbove = getPitch (chords[i]) > getPitch (chords[index]);
            numAbove += isAbove ? 1 : 0;
            numBelow += isAbove ? 0 : 1;
        }
        return numAbove > numBelow ? 1 : 0;
    }

    void addKeys (ScoreChord& chord, const ScoreChord& other)
    {
        chord.keys.insert (chord.keys.end(), other.keys.begin(), other.keys.end());
        std::ranges::sort (chord.keys);
        chord.keys.erase (std::ranges::unique (chord.keys).begin(), chord.keys.end());
        chord.end = juce::jmin (chord.end, other.end);
    }
} // namespace

juce::int64 findGrid (const std::vector<ScoreNote>& notes)
{
    const bool isExact = std::ranges::all_of (notes, [] (const ScoreNote& note) { return note.start % kThirtySecond == 0; });
    const bool isCoarse = std::ranges::all_of (notes, [] (const ScoreNote& note) { return note.start % kSixteenth == 0; });
    return isExact && !isCoarse ? kThirtySecond : kSixteenth;
}

std::vector<ScoreNote> quantize (std::vector<ScoreNote> notes, juce::int64 songEnd)
{
    const juce::int64 grid = findGrid (notes);
    for (ScoreNote& note : notes)
    {
        note.start = juce::jmin (songEnd - grid, (note.start + grid / 2) / grid * grid);
        note.end = juce::jlimit (note.start + grid, songEnd, (note.end + grid / 2) / grid * grid);
    }
    std::ranges::sort (notes, {}, &ScoreNote::start);

    std::map<int, ScoreNote*> sounding;
    for (ScoreNote& note : notes)
    {
        ScoreNote*& previous = sounding[note.key];
        if (previous != nullptr && previous->start < note.start)
        {
            previous->end = juce::jmin (previous->end, note.start);
        }
        previous = &note;
    }
    return notes;
}

std::vector<ScoreVoice> createVoices (const std::vector<ScoreNote>& notes, juce::int64 beat)
{
    std::vector<ScoreChord> chords = createChords (notes);
    trimLegato (chords, beat);
    fillShortGaps (chords, beat);

    std::vector<ScoreVoice> voices (2);
    for (size_t i = 0; i < chords.size(); ++i)
    {
        const ScoreChord& chord = chords[i];
        const auto isFree = [&voices, &chord] (size_t voice) { return voices[voice].empty() || voices[voice].back().end <= chord.start; };
        const size_t wanted = choosePosition (chords, i);
        const size_t position = isFree (wanted) || !isFree (1 - wanted) ? wanted : 1 - wanted;
        ScoreVoice& voice = voices[position];
        if (!isFree (position) && voice.back().start == chord.start)
        {
            addKeys (voice.back(), chord);
            continue;
        }
        if (!isFree (position))
        {
            voice.back().end = chord.start;
        }
        voice.push_back (chord);
    }
    if (voices.back().empty())
    {
        voices.pop_back();
    }
    return voices;
}

ScoreVoice createDrumVoice (const std::vector<ScoreNote>& notes, juce::int64 beat)
{
    std::vector<ScoreNote> hits (notes);
    for (ScoreNote& hit : hits)
    {
        hit.end = hit.start + 1;
    }

    std::vector<ScoreChord> chords = createChords (hits);
    fillShortGaps (chords, beat);
    return chords;
}

std::vector<NoteValue> splitDuration (juce::int64 start, juce::int64 end, const ScoreMeter& meter, bool isRest)
{
    const NoteValue* value = findValue (end - start);
    const bool fits =
        value != nullptr && (meter.isCompound() ? fitsIntoCompoundBeats (start, *value) : fitsIntoBeats (start, *value, isRest));
    if (fits)
        return {*value};

    const juce::int64 middle = findSplit (start, end, meter);
    if (middle >= end)
        return {};

    std::vector<NoteValue> values = splitDuration (start, middle, meter, isRest);
    const std::vector<NoteValue> rest = splitDuration (middle, end, meter, isRest);
    values.insert (values.end(), rest.begin(), rest.end());
    return values;
}

std::vector<TripletSpan> findTriplets (const std::set<juce::int64>& ticks, const ScoreMeter& meter)
{
    constexpr juce::int64 kQuarterTriplet = kPpq * 2 / 3;
    const juce::int64 beat = meter.isCompound() ? kEighth : static_cast<juce::int64> (kPpq);
    const juce::int64 measure = meter.getMeasure();
    std::vector<TripletSpan> spans;
    const auto getInside = [&ticks] (juce::int64 start, juce::int64 end)
    { return std::vector<juce::int64> (ticks.upper_bound (start), ticks.lower_bound (end)); };
    juce::int64 start = 0;
    while (start + beat <= measure)
    {
        const juce::int64 longEnd = start + 2 * kPpq;
        const std::vector<juce::int64> both = longEnd <= measure ? getInside (start, longEnd) : std::vector<juce::int64>();
        const bool isLong = !meter.isCompound() && start % (2 * kPpq) == 0 && !both.empty() &&
                            std::ranges::all_of (both, [start] (juce::int64 tick) { return (tick - start) % kQuarterTriplet == 0; });
        if (isLong)
        {
            spans.push_back ({start, longEnd});
            start = longEnd;
            continue;
        }

        const std::vector<juce::int64> inside = getInside (start, start + beat);
        if (std::ranges::any_of (inside, [start] (juce::int64 tick) { return (tick - start) % kShortest != 0; }))
        {
            spans.push_back ({start, start + beat});
        }
        start += beat;
    }
    return spans;
}

std::vector<NoteValue> splitTripletDuration (juce::int64 length)
{
    std::vector<NoteValue> values;
    while (length > 0)
    {
        const juce::int64 written = length * 3 / 2;
        const NoteValue* value = findValue (written);
        if (value == nullptr)
        {
            const std::vector<NoteValue>::const_iterator longest =
                std::ranges::find_if (kValues, [written] (const NoteValue& each) { return !each.isDotted && each.ticks <= written; });
            value = longest != kValues.end() ? &*longest : &kValues.back();
        }
        const juce::int64 ticks = juce::jmin (length, value->ticks * 2 / 3);
        values.push_back ({ticks, value->type, value->isDotted, value->numBeams});
        length -= ticks;
    }
    return values;
}
} // namespace syntra
