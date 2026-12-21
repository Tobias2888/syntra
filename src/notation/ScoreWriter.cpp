#include "notation/KeySignatures.h"
#include "notation/Score.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace syntra
{
namespace
{
    constexpr int kVoicesPerStaff = 4;
    constexpr int kAbbreviationLength = 5;
    constexpr int kDrumChannel = 10;
    constexpr float kFullDynamics = 90.0f;

    struct Piece
    {
        juce::int64 start = 0;
        NoteValue value;
        const ScoreChord* chord = nullptr;
        bool isTiedBefore = false;
        bool isTiedAfter = false;
        std::map<int, juce::String> accidentals;
        std::vector<juce::String> beams;
    };

    using Line = std::vector<Piece>;

    juce::XmlElement* addText (juce::XmlElement& parent, const char* name, const juce::String& text)
    {
        juce::XmlElement* element = parent.createNewChildElement (name);
        element->addTextElement (text);
        return element;
    }

    juce::String formatTempo (double bpm)
    {
        const juce::String text (bpm, 2);
        return text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    }

    Line createLine (const ScoreVoice& voice, juce::int64 start, const ScoreMeter& meter)
    {
        Line line;
        const juce::int64 end = start + meter.getMeasure();
        juce::int64 position = start;
        const auto add = [&line, &meter, start] (juce::int64 from, juce::int64 to, const ScoreChord* chord)
        {
            const std::vector<NoteValue> values = splitDuration (from - start, to - start, meter, chord == nullptr);
            for (const NoteValue& value : values)
            {
                const bool isSounding = chord != nullptr;
                line.push_back (
                    {from, value, chord, isSounding && from > chord->start, isSounding && from + value.ticks < chord->end, {}, {}});
                from += value.ticks;
            }
        };
        for (const ScoreChord& chord : voice)
        {
            if (chord.end <= start || chord.start >= end)
                continue;

            const juce::int64 from = juce::jmax (start, chord.start);
            const juce::int64 to = juce::jmin (end, chord.end);
            if (from > position)
            {
                add (position, from, nullptr);
            }
            add (from, to, &chord);
            position = to;
        }
        if (position > start && position < end)
        {
            add (position, end, nullptr);
        }
        return line;
    }

    void addAccidentals (std::vector<Line>& lines, int fifths)
    {
        std::vector<Piece*> pieces;
        for (Line& line : lines)
        {
            for (Piece& piece : line)
            {
                pieces.push_back (&piece);
            }
        }
        std::ranges::stable_sort (pieces, {}, [] (const Piece* piece) { return piece->start; });

        std::map<juce::String, int> shown;
        for (Piece* piece : pieces)
        {
            if (piece->chord == nullptr || piece->isTiedBefore)
                continue;

            for (const int key : piece->chord->keys)
            {
                const SpelledKey spelled = spellKey (key, fifths);
                const juce::String position = spelled.step + juce::String (spelled.octave);
                const std::map<juce::String, int>::const_iterator previous = shown.find (position);
                const int current = previous != shown.end() ? previous->second : getKeyAlter (spelled.step, fifths);
                if (spelled.alter == current)
                    continue;

                shown[position] = spelled.alter;
                piece->accidentals[key] = spelled.alter > 0 ? "sharp" : spelled.alter < 0 ? "flat" : "natural";
            }
        }
    }

    juce::String getBeamText (bool continuesBefore, bool continuesAfter, bool isFirst)
    {
        if (continuesBefore && continuesAfter)
            return "continue";
        if (continuesBefore)
            return "end";
        if (continuesAfter)
            return "begin";

        return isFirst ? "forward hook" : "backward hook";
    }

    void addBeams (Line& line, juce::int64 measureStart, juce::int64 beat)
    {
        const auto isBeamed = [&line] (size_t i) { return line[i].chord != nullptr && line[i].value.numBeams > 0; };
        const auto getBeat = [&line, measureStart, beat] (size_t i) { return (line[i].start - measureStart) / beat; };
        size_t first = 0;
        while (first < line.size())
        {
            size_t last = first;
            while (isBeamed (first) && last + 1 < line.size() && isBeamed (last + 1) && getBeat (last + 1) == getBeat (first))
            {
                ++last;
            }
            for (size_t i = first; last > first && i <= last; ++i)
            {
                for (int level = 1; level <= line[i].value.numBeams; ++level)
                {
                    const bool before = i > first && line[i - 1].value.numBeams >= level;
                    const bool after = i < last && line[i + 1].value.numBeams >= level;
                    line[i].beams.push_back (getBeamText (before, after, i == first));
                }
            }
            first = last + 1;
        }
    }

    void addClef (juce::XmlElement& attributes, const juce::String& clef, int staff)
    {
        static const std::map<juce::String, std::pair<juce::String, int>> signs{
            {"treble", {"G", 2}}, {"bass", {"F", 4}}, {"alto", {"C", 3}}, {"tenor", {"C", 4}}, {"percussion", {"percussion", 2}}};
        const std::map<juce::String, std::pair<juce::String, int>>::const_iterator sign = signs.find (clef);
        const std::pair<juce::String, int>& shown = sign != signs.end() ? sign->second : signs.at ("treble");
        juce::XmlElement* element = attributes.createNewChildElement ("clef");
        if (staff > 0)
        {
            element->setAttribute ("number", staff);
        }
        addText (*element, "sign", shown.first);
        addText (*element, "line", juce::String (shown.second));
    }

    class PartWriter
    {
    public:
        PartWriter (const Score& scoreToWrite, const ScorePart& partToWrite, const juce::String& partId)
            : score (scoreToWrite), part (partToWrite), id (partId)
        {
        }

        void writeHeader (juce::XmlElement& list) const
        {
            juce::XmlElement* header = list.createNewChildElement ("score-part");
            header->setAttribute ("id", id);
            addText (*header, "part-name", part.name);
            if (score.parts.size() > 1)
            {
                const bool isLong = part.name.length() > kAbbreviationLength;
                addText (*header, "part-abbreviation",
                         isLong ? part.name.substring (0, kAbbreviationLength - 1).trimEnd() + "." : part.name);
            }
            const std::set<int> drums = getDrums();
            for (const int key : drums)
            {
                juce::XmlElement* instrument = header->createNewChildElement ("score-instrument");
                instrument->setAttribute ("id", getDrumId (key));
                addText (*instrument, "instrument-name", juce::MidiMessage::getRhythmInstrumentName (key));
            }
            for (const int key : drums)
            {
                juce::XmlElement* instrument = header->createNewChildElement ("midi-instrument");
                instrument->setAttribute ("id", getDrumId (key));
                addText (*instrument, "midi-channel", juce::String (kDrumChannel));
                addText (*instrument, "midi-unpitched", juce::String (key + 1));
            }
        }

        void writeMeasures (juce::XmlElement& parent, bool showsTempo) const
        {
            juce::XmlElement* element = parent.createNewChildElement ("part");
            element->setAttribute ("id", id);
            for (int number = 0; number < score.numMeasures; ++number)
            {
                juce::XmlElement* measure = element->createNewChildElement ("measure");
                measure->setAttribute ("number", number + 1);
                if (number == 0)
                {
                    writeAttributes (*measure);
                }
                if (number == 0 && showsTempo)
                {
                    writeTempo (*measure);
                }
                for (size_t staff = 0; staff < part.staves.size(); ++staff)
                {
                    writeStaff (*measure, staff, number * score.meter.getMeasure());
                }
            }
        }

    private:
        std::set<int> getDrums() const
        {
            std::set<int> drums;
            for (const ScoreStaff& staff : part.staves)
            {
                for (const ScoreVoice& voice : staff.voices)
                {
                    for (const ScoreChord& chord : voice)
                    {
                        drums.insert (chord.keys.begin(), chord.keys.end());
                    }
                }
            }
            return part.isDrums ? drums : std::set<int>();
        }

        juce::String getDrumId (int key) const { return id + "-I" + juce::String (key); }

        void writeAttributes (juce::XmlElement& measure) const
        {
            juce::XmlElement* attributes = measure.createNewChildElement ("attributes");
            addText (*attributes, "divisions", juce::String (kPpq));
            addText (*attributes->createNewChildElement ("key"), "fifths", juce::String (part.isDrums ? 0 : part.fifths));
            juce::XmlElement* time = attributes->createNewChildElement ("time");
            addText (*time, "beats", juce::String (score.meter.beats));
            addText (*time, "beat-type", juce::String (score.meter.beatType));
            const int numStaves = static_cast<int> (part.staves.size());
            if (numStaves > 1)
            {
                addText (*attributes, "staves", juce::String (numStaves));
            }
            for (int i = 0; i < numStaves; ++i)
            {
                addClef (*attributes, part.staves[static_cast<size_t> (i)].clef, numStaves > 1 ? i + 1 : 0);
            }
            const io::InstrumentTransposition& transposition = part.transposition;
            if (transposition.isTransposing())
            {
                // written notes: other programs can switch to concert pitch (sounding = written + chromatic)
                juce::XmlElement* transpose = attributes->createNewChildElement ("transpose");
                addText (*transpose, "diatonic", juce::String (transposition.diatonic % 7));
                addText (*transpose, "chromatic", juce::String (transposition.chromatic % 12));
                if (transposition.getOctaves() != 0)
                {
                    addText (*transpose, "octave-change", juce::String (transposition.getOctaves()));
                }
            }
        }

        void writeTempo (juce::XmlElement& measure) const
        {
            juce::XmlElement* direction = measure.createNewChildElement ("direction");
            direction->setAttribute ("placement", "above");
            juce::XmlElement* metronome = direction->createNewChildElement ("direction-type")->createNewChildElement ("metronome");
            addText (*metronome, "beat-unit", "quarter");
            addText (*metronome, "per-minute", formatTempo (score.bpm));
            direction->createNewChildElement ("sound")->setAttribute ("tempo", score.bpm);
        }

        void writeStaff (juce::XmlElement& measure, size_t staff, juce::int64 start) const
        {
            std::vector<Line> lines;
            for (const ScoreVoice& voice : part.staves[staff].voices)
            {
                const Line line = createLine (voice, start, score.meter);
                if (!line.empty())
                {
                    lines.push_back (line);
                }
            }
            if (!part.isDrums)
            {
                addAccidentals (lines, part.fifths);
            }
            if (staff > 0)
            {
                writeBackup (measure);
            }
            if (lines.empty())
            {
                writeEmptyMeasure (measure, staff);
                return;
            }

            for (size_t i = 0; i < lines.size(); ++i)
            {
                addBeams (lines[i], start, score.meter.getBeat());
                if (i > 0)
                {
                    writeBackup (measure);
                }
                for (const Piece& piece : lines[i])
                {
                    writePiece (measure, piece, staff, i);
                }
            }
        }

        void writeBackup (juce::XmlElement& measure) const
        {
            addText (*measure.createNewChildElement ("backup"), "duration", juce::String (score.meter.getMeasure()));
        }

        juce::String getVoiceName (size_t staff, size_t voice) const { return juce::String (staff * kVoicesPerStaff + voice + 1); }

        void writeStaffNumber (juce::XmlElement& note, size_t staff) const
        {
            if (part.staves.size() > 1)
            {
                addText (note, "staff", juce::String (staff + 1));
            }
        }

        void writeEmptyMeasure (juce::XmlElement& measure, size_t staff) const
        {
            juce::XmlElement* note = measure.createNewChildElement ("note");
            note->createNewChildElement ("rest")->setAttribute ("measure", "yes");
            addText (*note, "duration", juce::String (score.meter.getMeasure()));
            addText (*note, "voice", getVoiceName (staff, 0));
            writeStaffNumber (*note, staff);
        }

        void writePiece (juce::XmlElement& measure, const Piece& piece, size_t staff, size_t voice) const
        {
            if (piece.chord == nullptr)
            {
                writeRest (measure, piece, staff, voice);
                return;
            }

            std::set<juce::String> positions;
            for (const int key : getShownKeys (*piece.chord))
            {
                const DrumSign sign = getDrumSign (key);
                const bool isFirst = positions.empty();
                const juce::String position = part.isDrums ? sign.step + juce::String (sign.octave) : juce::String (key);
                if (positions.insert (position).second)
                {
                    writeNote (measure, piece, key, staff, voice, !isFirst);
                }
            }
        }

        std::vector<int> getShownKeys (const ScoreChord& chord) const
        {
            static constexpr std::array<int, 3> kImportantDrums{46, 38, 40};
            std::vector<int> keys (chord.keys);
            if (part.isDrums)
            {
                std::ranges::stable_partition (keys,
                                               [] (int key) { return std::ranges::find (kImportantDrums, key) != kImportantDrums.end(); });
            }
            return keys;
        }

        void writeRest (juce::XmlElement& measure, const Piece& piece, size_t staff, size_t voice) const
        {
            juce::XmlElement* rest = measure.createNewChildElement (voice > 0 ? "forward" : "note");
            if (voice == 0)
            {
                rest->createNewChildElement ("rest");
            }
            addText (*rest, "duration", juce::String (piece.value.ticks));
            addText (*rest, "voice", getVoiceName (staff, voice));
            if (voice == 0)
            {
                addText (*rest, "type", piece.value.type);
            }
            if (voice == 0 && piece.value.isDotted)
            {
                rest->createNewChildElement ("dot");
            }
            writeStaffNumber (*rest, staff);
        }

        void writePitch (juce::XmlElement& note, int key) const
        {
            if (part.isDrums)
            {
                const DrumSign sign = getDrumSign (key);
                juce::XmlElement* unpitched = note.createNewChildElement ("unpitched");
                addText (*unpitched, "display-step", sign.step);
                addText (*unpitched, "display-octave", juce::String (sign.octave));
                return;
            }

            const SpelledKey spelled = spellKey (key, part.fifths);
            juce::XmlElement* pitch = note.createNewChildElement ("pitch");
            addText (*pitch, "step", spelled.step);
            if (spelled.alter != 0)
            {
                addText (*pitch, "alter", juce::String (spelled.alter));
            }
            addText (*pitch, "octave", juce::String (spelled.octave));
        }

        void writeNote (juce::XmlElement& measure, const Piece& piece, int key, size_t staff, size_t voice, bool isChordNote) const
        {
            juce::XmlElement* note = measure.createNewChildElement ("note");
            if (!piece.isTiedBefore)
            {
                note->setAttribute ("dynamics", juce::roundToInt (piece.chord->velocity * 127.0f / kFullDynamics * 100.0f));
            }
            if (isChordNote)
            {
                note->createNewChildElement ("chord");
            }
            writePitch (*note, key);
            addText (*note, "duration", juce::String (piece.value.ticks));
            writeTies (*note, "tie", piece);
            if (part.isDrums)
            {
                note->createNewChildElement ("instrument")->setAttribute ("id", getDrumId (key));
            }
            addText (*note, "voice", getVoiceName (staff, voice));
            addText (*note, "type", piece.value.type);
            if (piece.value.isDotted)
            {
                note->createNewChildElement ("dot");
            }

            const std::map<int, juce::String>::const_iterator accidental = piece.accidentals.find (key);
            if (accidental != piece.accidentals.end())
            {
                addText (*note, "accidental", accidental->second);
            }
            if (part.isDrums && getDrumSign (key).head != "normal")
            {
                addText (*note, "notehead", getDrumSign (key).head);
            }
            writeStaffNumber (*note, staff);
            for (size_t i = 0; !isChordNote && i < piece.beams.size(); ++i)
            {
                addText (*note, "beam", piece.beams[i])->setAttribute ("number", static_cast<int> (i) + 1);
            }
            if (piece.isTiedBefore || piece.isTiedAfter)
            {
                writeTies (*note->createNewChildElement ("notations"), "tied", piece);
            }
        }

        static void writeTies (juce::XmlElement& parent, const char* name, const Piece& piece)
        {
            if (piece.isTiedBefore)
            {
                parent.createNewChildElement (name)->setAttribute ("type", "stop");
            }
            if (piece.isTiedAfter)
            {
                parent.createNewChildElement (name)->setAttribute ("type", "start");
            }
        }

        const Score& score;
        const ScorePart& part;
        juce::String id;
    };
} // namespace

std::unique_ptr<juce::XmlElement> createScoreXml (const Score& score)
{
    std::unique_ptr<juce::XmlElement> xml = std::make_unique<juce::XmlElement> ("score-partwise");
    xml->setAttribute ("version", "4.0");
    addText (*xml->createNewChildElement ("work"), "work-title", score.title);
    addText (*xml->createNewChildElement ("identification")->createNewChildElement ("encoding"), "software", "SYNTRA");

    std::vector<PartWriter> writers;
    for (const ScorePart& part : score.parts)
    {
        writers.emplace_back (score, part, "P" + juce::String (writers.size() + 1));
    }
    juce::XmlElement* list = xml->createNewChildElement ("part-list");
    for (const PartWriter& writer : writers)
    {
        writer.writeHeader (*list);
    }
    for (size_t i = 0; i < writers.size(); ++i)
    {
        writers[i].writeMeasures (*xml, i == 0);
    }
    return xml;
}
} // namespace syntra
