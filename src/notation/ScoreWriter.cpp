#include "notation/KeySignatures.h"
#include "notation/Score.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <functional>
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
        const TripletSpan* triplet = nullptr;

        juce::int64 getEnd() const { return start + value.ticks; }
        bool isTiedToPrevious (int key) const { return isTiedBefore || (start == chord->start && chord->tiedBefore.contains (key)); }
        bool isTiedToNext (int key) const { return isTiedAfter || (getEnd() == chord->end && chord->tiedAfter.contains (key)); }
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

    std::vector<TripletSpan> findTriplets (const ScoreVoice& voice, juce::int64 start, const ScoreMeter& meter)
    {
        std::set<juce::int64> ticks;
        for (const ScoreChord& chord : voice)
        {
            ticks.insert ({chord.start - start, chord.end - start});
        }
        std::vector<TripletSpan> spans = findTriplets (ticks, meter);
        for (TripletSpan& span : spans)
        {
            span = {span.start + start, span.end + start};
        }
        return spans;
    }

    void addPieces (Line& line, juce::int64 from, juce::int64 to, const ScoreChord* chord, const std::vector<TripletSpan>& triplets,
                    const std::function<std::vector<NoteValue> (juce::int64, juce::int64)>& split)
    {
        while (from < to)
        {
            const std::vector<TripletSpan>::const_iterator next =
                std::ranges::find_if (triplets, [from] (const TripletSpan& span) { return span.end > from; });
            const TripletSpan* triplet = next != triplets.end() && next->start <= from ? &*next : nullptr;
            const juce::int64 limit = next == triplets.end() ? to : (triplet != nullptr ? next->end : next->start);
            const juce::int64 end = juce::jmin (to, limit);
            for (const NoteValue& value : triplet != nullptr ? splitTripletDuration (end - from) : split (from, end))
            {
                const bool isSounding = chord != nullptr;
                line.push_back ({from,
                                 value,
                                 chord,
                                 isSounding && from > chord->start,
                                 isSounding && from + value.ticks < chord->end,
                                 {},
                                 {},
                                 triplet});
                from += value.ticks;
            }
            from = end;
        }
    }

    Line createLine (const ScoreVoice& voice, juce::int64 start, const ScoreMeter& meter, const std::vector<TripletSpan>& triplets)
    {
        Line line;
        const juce::int64 end = start + meter.getMeasure();
        juce::int64 position = start;
        const auto add = [&line, &meter, &triplets, start] (juce::int64 from, juce::int64 to, const ScoreChord* chord)
        {
            addPieces (line, from, to, chord, triplets, [&meter, chord, start] (juce::int64 first, juce::int64 last)
                       { return splitDuration (first - start, last - start, meter, chord == nullptr); });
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

    SpelledKey spell (const ScoreChord& chord, int key, int fifths)
    {
        const std::map<int, int>::const_iterator alter = chord.alters.find (key);
        return alter != chord.alters.end() ? spellKey (key, fifths, alter->second) : spellKey (key, fifths);
    }

    juce::String getAccidentalName (int alter)
    {
        static const std::array<juce::String, 5> names{"flat-flat", "flat", "natural", "sharp", "double-sharp"};
        return names[static_cast<size_t> (juce::jlimit (-2, 2, alter) + 2)];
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
            if (piece->chord == nullptr)
                continue;

            for (const int key : piece->chord->keys)
            {
                if (piece->isTiedToPrevious (key))
                    continue;

                const SpelledKey spelled = spell (*piece->chord, key, fifths);
                const juce::String position = spelled.step + juce::String (spelled.octave);
                const std::map<juce::String, int>::const_iterator previous = shown.find (position);
                const int current = previous != shown.end() ? previous->second : getKeyAlter (spelled.step, fifths);
                if (spelled.alter == current)
                    continue;

                shown[position] = spelled.alter;
                piece->accidentals[key] = getAccidentalName (spelled.alter);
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
        const auto getBeat = [&line, measureStart, beat] (size_t i)
        { return ((line[i].triplet != nullptr ? line[i].triplet->start : line[i].start) - measureStart) / beat; };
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
        PartWriter (const Score& scoreToWrite, int partIndex, std::vector<ScoreSymbol>* list)
            : score (scoreToWrite)
            , part (scoreToWrite.parts[static_cast<size_t> (partIndex)])
            , index (partIndex)
            , id ("P" + juce::String (partIndex + 1))
            , symbols (list)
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

        void addSymbol (juce::XmlElement& note, size_t staff, size_t voice, juce::int64 start, juce::int64 ticks, int source,
                        bool isWholeMeasure = false) const
        {
            if (symbols == nullptr)
                return;

            const juce::String symbolId = "s" + juce::String (symbols->size());
            note.setAttribute ("id", symbolId);
            symbols->push_back ({symbolId, index, static_cast<int> (staff), static_cast<int> (voice),
                                 start, ticks, source, isWholeMeasure});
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
            const std::vector<ScoreVoice>& voices = part.staves[staff].voices;
            std::vector<std::vector<TripletSpan>> triplets (voices.size());
            std::vector<Line> lines;
            for (size_t i = 0; i < voices.size(); ++i)
            {
                if (score.isWritten)
                {
                    triplets[i] = findTriplets (voices[i], start, score.meter);
                }
                const Line line = createLine (voices[i], start, score.meter, triplets[i]);
                if (!line.empty() || score.isWritten)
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
            if (lines.empty() || lines.front().empty())
            {
                writeEmptyMeasure (measure, staff, start);
            }

            for (size_t i = 0; i < lines.size(); ++i)
            {
                if (lines[i].empty())
                    continue;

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

        void writeEmptyMeasure (juce::XmlElement& measure, size_t staff, juce::int64 start) const
        {
            juce::XmlElement* note = measure.createNewChildElement ("note");
            addSymbol (*note, staff, 0, start, score.meter.getMeasure(), -1, true);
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
                if (positions.insert (position).second || score.isWritten)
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
            const bool isShown = voice == 0 || score.isWritten;
            juce::XmlElement* rest = measure.createNewChildElement (isShown ? "note" : "forward");
            if (isShown)
            {
                addSymbol (*rest, staff, voice, piece.start, piece.value.ticks, -1);
                rest->createNewChildElement ("rest");
            }
            addText (*rest, "duration", juce::String (piece.value.ticks));
            addText (*rest, "voice", getVoiceName (staff, voice));
            if (isShown)
            {
                addText (*rest, "type", piece.value.type);
            }
            if (isShown && piece.value.isDotted)
            {
                rest->createNewChildElement ("dot");
            }
            writeTripletRatio (*rest, piece);
            writeStaffNumber (*rest, staff);
            if (isOnTripletEdge (piece))
            {
                writeTriplet (*rest->createNewChildElement ("notations"), piece);
            }
        }

        static bool isOnTripletEdge (const Piece& piece)
        {
            return piece.triplet != nullptr && (piece.start == piece.triplet->start || piece.getEnd() == piece.triplet->end);
        }

        static void writeTripletRatio (juce::XmlElement& note, const Piece& piece)
        {
            if (piece.triplet == nullptr)
                return;

            juce::XmlElement* ratio = note.createNewChildElement ("time-modification");
            addText (*ratio, "actual-notes", "3");
            addText (*ratio, "normal-notes", "2");
        }

        static void writeTriplet (juce::XmlElement& notations, const Piece& piece)
        {
            if (piece.triplet != nullptr && piece.start == piece.triplet->start)
            {
                notations.createNewChildElement ("tuplet")->setAttribute ("type", "start");
            }
            if (piece.triplet != nullptr && piece.getEnd() == piece.triplet->end)
            {
                notations.createNewChildElement ("tuplet")->setAttribute ("type", "stop");
            }
        }

        void writePitch (juce::XmlElement& note, const ScoreChord& chord, int key) const
        {
            if (part.isDrums)
            {
                const DrumSign sign = getDrumSign (key);
                juce::XmlElement* unpitched = note.createNewChildElement ("unpitched");
                addText (*unpitched, "display-step", sign.step);
                addText (*unpitched, "display-octave", juce::String (sign.octave));
                return;
            }

            const SpelledKey spelled = spell (chord, key, part.fifths);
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
            const std::map<int, int>::const_iterator source = piece.chord->sources.find (key);
            if (source != piece.chord->sources.end())
            {
                addSymbol (*note, staff, voice, piece.start, piece.value.ticks, source->second);
            }
            if (!piece.isTiedToPrevious (key))
            {
                note->setAttribute ("dynamics", juce::roundToInt (piece.chord->velocity * 127.0f / kFullDynamics * 100.0f));
            }
            if (isChordNote)
            {
                note->createNewChildElement ("chord");
            }
            writePitch (*note, *piece.chord, key);
            addText (*note, "duration", juce::String (piece.value.ticks));
            writeTies (*note, "tie", piece, key);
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
            writeTripletRatio (*note, piece);
            if (part.isDrums && getDrumSign (key).head != "normal")
            {
                addText (*note, "notehead", getDrumSign (key).head);
            }
            writeStaffNumber (*note, staff);
            for (size_t i = 0; !isChordNote && i < piece.beams.size(); ++i)
            {
                addText (*note, "beam", piece.beams[i])->setAttribute ("number", static_cast<int> (i) + 1);
            }
            const bool isTied = piece.isTiedToPrevious (key) || piece.isTiedToNext (key);
            const bool showsTriplet = !isChordNote && isOnTripletEdge (piece);
            if (!isTied && !showsTriplet)
                return;

            juce::XmlElement* notations = note->createNewChildElement ("notations");
            writeTies (*notations, "tied", piece, key);
            if (showsTriplet)
            {
                writeTriplet (*notations, piece);
            }
        }

        static void writeTies (juce::XmlElement& parent, const char* name, const Piece& piece, int key)
        {
            if (piece.isTiedToPrevious (key))
            {
                parent.createNewChildElement (name)->setAttribute ("type", "stop");
            }
            if (piece.isTiedToNext (key))
            {
                parent.createNewChildElement (name)->setAttribute ("type", "start");
            }
        }

        const Score& score;
        const ScorePart& part;
        int index;
        juce::String id;
        std::vector<ScoreSymbol>* symbols;
    };
} // namespace

std::unique_ptr<juce::XmlElement> createScoreXml (const Score& score, std::vector<ScoreSymbol>* symbols)
{
    std::unique_ptr<juce::XmlElement> xml = std::make_unique<juce::XmlElement> ("score-partwise");
    xml->setAttribute ("version", "4.0");
    addText (*xml->createNewChildElement ("work"), "work-title", score.title);
    addText (*xml->createNewChildElement ("identification")->createNewChildElement ("encoding"), "software", "SYNTRA");

    std::vector<PartWriter> writers;
    for (size_t i = 0; i < score.parts.size(); ++i)
    {
        writers.emplace_back (score, static_cast<int> (i), symbols);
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
