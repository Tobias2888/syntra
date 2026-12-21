#include "notation/WrittenScore.h"

#include "model/SheetGrid.h"

#include <algorithm>
#include <array>
#include <set>

namespace syntra
{
namespace
{
    constexpr int kMiddleC = 60;
    constexpr int kNumVoices = 2;

    struct Written
    {
        juce::int64 start = 0;
        juce::int64 end = 0;
        int key = 60;
        int source = 0;
        std::optional<int> alter;
        float velocity = 0.8f;
    };

    ScoreVoice createVoice (const std::vector<Written>& notes)
    {
        std::set<juce::int64> ticks;
        for (const Written& note : notes)
        {
            ticks.insert ({note.start, note.end});
        }

        ScoreVoice voice;
        for (std::set<juce::int64>::const_iterator tick = ticks.begin(); tick != ticks.end() && std::next (tick) != ticks.end(); ++tick)
        {
            ScoreChord chord{*tick, *std::next (tick), {}, 0.0f};
            for (const Written& note : notes)
            {
                if (note.start > chord.start || note.end <= chord.start)
                    continue;

                chord.keys.push_back (note.key);
                chord.sources[note.key] = note.source;
                chord.velocity = juce::jmax (chord.velocity, note.velocity);
                if (note.alter.has_value())
                {
                    chord.alters[note.key] = *note.alter;
                }
                if (note.start < chord.start)
                {
                    chord.tiedBefore.insert (note.key);
                }
                if (note.end > chord.end)
                {
                    chord.tiedAfter.insert (note.key);
                }
            }
            if (chord.keys.empty())
                continue;

            std::ranges::sort (chord.keys);
            chord.keys.erase (std::ranges::unique (chord.keys).begin(), chord.keys.end());
            voice.push_back (std::move (chord));
        }
        return voice;
    }

    int getNaturalKey (int position)
    {
        static constexpr std::array<int, 7> kSteps{0, 2, 4, 5, 7, 9, 11};
        const int step = juce::negativeAwareModulo (position, 7);
        return (position - step) / 7 * 12 + kSteps[static_cast<size_t> (step)];
    }

    std::optional<int> transposeAlter (int key, int alter, const io::InstrumentTransposition& transposition)
    {
        int position = key / 12 * 7 - 7;
        while (getNaturalKey (position) < key - alter)
        {
            ++position;
        }
        const int written = transposition.toWritten (key) - getNaturalKey (position - transposition.diatonic);
        return std::abs (written) <= 2 ? std::optional<int> (written) : std::nullopt;
    }

    ScoreChord transposeChord (const ScoreChord& chord, const io::InstrumentTransposition& transposition, bool keepsAlters)
    {
        ScoreChord moved{chord.start, chord.end, {}, chord.velocity};
        for (const int key : chord.keys)
        {
            const int written = transposition.toWritten (key);
            moved.keys.push_back (written);
            const std::map<int, int>::const_iterator source = chord.sources.find (key);
            if (source != chord.sources.end())
            {
                moved.sources[written] = source->second;
            }
            const std::map<int, int>::const_iterator alter = chord.alters.find (key);
            const std::optional<int> writtenAlter =
                keepsAlters && alter != chord.alters.end() ? transposeAlter (key, alter->second, transposition) : std::nullopt;
            if (writtenAlter.has_value())
            {
                moved.alters[written] = *writtenAlter;
            }
            if (chord.tiedBefore.contains (key))
            {
                moved.tiedBefore.insert (written);
            }
            if (chord.tiedAfter.contains (key))
            {
                moved.tiedAfter.insert (written);
            }
        }
        return moved;
    }

    std::vector<ScoreStaff> createStaves (const NoteList& list, const WrittenPart& part, juce::int64 end, std::vector<Note>& sources)
    {
        const bool isGrand = part.clef == "grand";
        std::vector<ScoreStaff> staves;
        for (const juce::String& clef : isGrand ? juce::StringArray{"treble", "bass"} : juce::StringArray{part.clef})
        {
            staves.push_back ({clef, {}});
        }

        const std::vector<Note> notes = list.getNotes();
        std::vector<SheetNote> fitted;
        for (const Note& note : notes)
        {
            const int lane = getWrittenStaff (note, isGrand) * kNumVoices + note.getVoice();
            fitted.push_back ({note.getStart(), note.getStart() + note.getLength(), note.getKey(), lane});
        }
        fitToSheet (fitted);

        std::vector<std::vector<Written>> lanes (staves.size() * kNumVoices);
        for (size_t i = 0; i < notes.size(); ++i)
        {
            if (fitted[i].isDropped || fitted[i].start >= end)
                continue;

            lanes[static_cast<size_t> (fitted[i].lane)].push_back ({fitted[i].start, juce::jmin (end, fitted[i].end),
                                                                    part.drumKey.value_or (notes[i].getKey()),
                                                                    static_cast<int> (sources.size()), notes[i].getAccidental(),
                                                                    notes[i].getVelocity()});
            sources.push_back (notes[i]);
        }
        for (size_t staff = 0; staff < staves.size(); ++staff)
        {
            for (size_t voice = 0; voice < static_cast<size_t> (kNumVoices); ++voice)
            {
                staves[staff].voices.push_back (createVoice (lanes[staff * kNumVoices + voice]));
            }
        }
        return staves;
    }

    void copyNotes (const NoteList& source, NoteList target, juce::Range<juce::int64> range, juce::int64 shift)
    {
        if (!target.getTree().hasProperty (ids::clef) && source.getTree().hasProperty (ids::clef))
        {
            target.setClef (source.getClef(), nullptr);
        }
        target.setKeySig (target.getKeySig() != 0 ? target.getKeySig() : source.getKeySig(), nullptr);
        for (const Note& note : source.getNotes())
        {
            if (!range.contains (note.getStart()))
                continue;

            Note copy (note.getTree().createCopy());
            copy.setStart (note.getStart() + shift, nullptr);
            copy.setLength (juce::jmin (note.getLength(), range.getEnd() - note.getStart()), nullptr);
            target.getTree().appendChild (copy.getTree(), nullptr);
        }
    }

    void addClip (Pattern target, const Pattern& pattern, const Clip& clip)
    {
        const juce::int64 patternLength = juce::jmax ((juce::int64) 1, pattern.getLengthTicks());
        juce::int64 position = clip.getOffset() % patternLength;
        juce::int64 done = 0;
        while (done < clip.getLength())
        {
            const juce::int64 segment = juce::jmin (patternLength - position, clip.getLength() - done);
            for (const NoteList& list : pattern.getNoteLists())
            {
                copyNotes (list, target.getNoteList (list.getChannelId(), true, nullptr), {position, position + segment},
                           clip.getStart() + done - position);
            }
            done += segment;
            position = 0;
        }
    }
} // namespace

int getKeySignature (const Pattern& pattern)
{
    for (const NoteList& list : pattern.getNoteLists())
    {
        if (list.getKeySig() != 0)
            return list.getKeySig();
    }
    return 0;
}

juce::String getWrittenClef (const NoteList& list, const Channel& channel)
{
    if (list.getTree().hasProperty (ids::clef))
        return list.getClef();

    const std::vector<Note> notes = list.getNotes();
    const bool hasOneKey = std::ranges::all_of (notes, [&notes] (const Note& note) { return note.getKey() == notes.front().getKey(); });
    return hasOneKey && findDrumKey (channel).has_value() ? "percussion" : chooseClef (channel);
}

int getWrittenStaff (const Note& note, bool isGrand)
{
    if (!isGrand)
        return 0;

    return juce::jlimit (0, 1, note.getStaff().value_or (note.getKey() >= kMiddleC ? 0 : 1));
}

WrittenScore createWrittenScore (const Project& project, const Pattern& pattern, const juce::String& channelId)
{
    WrittenScore written;
    Score& score = written.score;
    score.isWritten = true;
    score.title = pattern.getName();
    score.bpm = project.getBpm();
    score.meter = {juce::jmax (1, project.getTimeSigNumerator()), juce::jmax (1, project.getTimeSigDenominator())};
    score.fifths = getKeySignature (pattern);
    const juce::int64 measure = score.meter.getMeasure();
    score.numMeasures = static_cast<int> (juce::jmax<juce::int64> (1, (pattern.getLengthTicks() + measure - 1) / measure));

    const std::vector<NoteList> lists = pattern.getNoteLists();
    for (const Channel& channel : project.getChannels())
    {
        const std::vector<NoteList>::const_iterator list =
            std::ranges::find_if (lists, [&channel] (const NoteList& each) { return each.getChannelId() == channel.getId(); });
        if (list == lists.end() || (channelId.isNotEmpty() && channel.getId() != channelId))
            continue;

        WrittenPart part{channel.getId(), getWrittenClef (*list, channel)};
        if (part.isDrums() && !isDrumKit (channel))
        {
            part.drumKey = findDrumKey (channel);
        }
        score.parts.push_back (
            {channel.getName(), part.isDrums(), score.fifths, {}, createStaves (*list, part, score.numMeasures * measure, written.notes)});
        written.parts.push_back (part);
    }
    return written;
}

void transposeForPlayers (const Project& project, bool isConcertPitch, WrittenScore& written)
{
    for (size_t i = 0; i < written.parts.size(); ++i)
    {
        ScorePart& part = written.score.parts[i];
        const io::InstrumentTransposition transposition = io::findTransposition (project.findChannel (written.parts[i].channelId));
        if (part.isDrums)
            continue;
        if (transposition.key.isNotEmpty() && !part.name.containsIgnoreCase (" in " + transposition.key))
        {
            part.name += " in " + transposition.key;
        }
        if (isConcertPitch || !transposition.isTransposing())
            continue;

        const int wanted = part.fifths + transposition.getWrittenFifthsShift();
        part.fifths = io::shiftKeySignature (part.fifths, transposition.getWrittenFifthsShift());
        part.transposition = transposition;
        for (ScoreStaff& staff : part.staves)
        {
            for (ScoreVoice& voice : staff.voices)
            {
                for (ScoreChord& chord : voice)
                {
                    chord = transposeChord (chord, transposition, part.fifths == wanted);
                }
            }
        }
    }
}

Pattern joinPatterns (const Project& project)
{
    std::set<int> mutedTracks;
    for (const Track& track : project.getTracks())
    {
        if (track.isMuted())
        {
            mutedTracks.insert (track.getIndex());
        }
    }

    Pattern joined (juce::ValueTree (ids::PATTERN));
    juce::int64 end = 0;
    for (const Clip& clip : project.getClips())
    {
        const Pattern pattern = project.findPattern (clip.getRefId());
        if (clip.getKind() != "pattern" || clip.isMuted() || mutedTracks.contains (clip.getTrack()) || !pattern.isValid())
            continue;
        if (!pattern.isSheetMusic() || std::abs (clip.getSpeed() - 1.0) > 1.0e-6 || juce::roundToInt (clip.getPitchSemis()) != 0)
            return {};

        addClip (joined, pattern, clip);
        end = juce::jmax (end, clip.getStart() + clip.getLength());
    }
    joined.setLengthTicks (end, nullptr);
    joined.setSheetMusic (end > 0, nullptr);
    return joined;
}
} // namespace syntra
