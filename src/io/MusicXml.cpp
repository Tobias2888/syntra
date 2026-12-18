#include "io/MusicXml.h"
#include "io/TransposingInstruments.h"

#include "engine/ProcessorRegistry.h"
#include "engine/Sequence.h"

#include <map>
#include <set>

namespace syntra::io
{
namespace
{
    struct PlainNote
    {
        juce::int64 start, end;
        int key;
        float velocity;
    };

    // ---- export helpers -----------------------------------------------------------------------------------
    struct NoteValue
    {
        juce::int64 ticks;
        const char* type;
        bool dotted;
        bool triplet = false; // 3 in the time of 2
    };

    // longest first; dotted values right after their plain value would win too often, so sort by length
    const std::vector<NoteValue>& noteValues()
    {
        static const std::vector<NoteValue> values = []
        {
            std::vector<NoteValue> v;
            const std::pair<juce::int64, const char*> plain[] = {{kPpq * 4, "whole"},  {kPpq * 2, "half"}, {kPpq, "quarter"},
                                                                 {kPpq / 2, "eighth"}, {kPpq / 4, "16th"}, {kPpq / 8, "32nd"},
                                                                 {kPpq / 16, "64th"}};
            for (auto& [ticks, type] : plain)
            {
                v.push_back ({ticks + ticks / 2, type, true});
                v.push_back ({ticks, type, false});
            }
            std::sort (v.begin(), v.end(), [] (const NoteValue& a, const NoteValue& b) { return a.ticks > b.ticks; });
            return v;
        }();
        return values;
    }

    /** Splits a duration into note values (longest first). */
    std::vector<NoteValue> splitDuration (juce::int64 ticks)
    {
        std::vector<NoteValue> parts;
        for (auto& v : noteValues())
            while (ticks >= v.ticks)
            {
                parts.push_back (v);
                ticks -= v.ticks;
            }
        return parts; // a remainder below a 64th is dropped (grid is at least that)
    }

    /** Splits a duration inside a triplet beat into triplet values (quarter, eighth and 16th triplets). */
    std::vector<NoteValue> splitTripletDuration (juce::int64 ticks)
    {
        static const NoteValue values[] = {
            {kPpq * 2 / 3, "quarter", false, true}, {kPpq / 3, "eighth", false, true}, {kPpq / 6, "16th", false, true}};
        std::vector<NoteValue> parts;
        for (auto& v : values)
            while (ticks >= v.ticks)
            {
                parts.push_back (v);
                ticks -= v.ticks;
            }
        return parts;
    }

    /** Writes type, dot and (for triplets) the time modification of a note or rest. */
    void addValue (juce::XmlElement& note, const NoteValue& value)
    {
        note.createNewChildElement ("type")->addTextElement (value.type);
        if (value.dotted)
            note.createNewChildElement ("dot");
        if (value.triplet)
        {
            auto* mod = note.createNewChildElement ("time-modification");
            mod->createNewChildElement ("actual-notes")->addTextElement ("3");
            mod->createNewChildElement ("normal-notes")->addTextElement ("2");
        }
    }

    juce::XmlElement& notationsOf (juce::XmlElement& note)
    {
        if (auto* n = note.getChildByName ("notations"))
            return *n;
        return *note.createNewChildElement ("notations");
    }

    void addPitch (juce::XmlElement& note, int key, bool flats)
    {
        static const char* sharpSteps[] = {"C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B"};
        static const int sharpAlter[] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
        static const char* flatSteps[] = {"C", "D", "D", "E", "E", "F", "G", "G", "A", "A", "B", "B"};
        static const int flatAlter[] = {0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0};
        const int pc = ((key % 12) + 12) % 12;
        auto* pitch = note.createNewChildElement ("pitch");
        pitch->createNewChildElement ("step")->addTextElement (flats ? flatSteps[pc] : sharpSteps[pc]);
        if (const int alter = flats ? flatAlter[pc] : sharpAlter[pc]; alter != 0)
            pitch->createNewChildElement ("alter")->addTextElement (juce::String (alter));
        pitch->createNewChildElement ("octave")->addTextElement (juce::String (key / 12 - 1));
    }

    void addClef (juce::XmlElement& attributes, const juce::String& clef)
    {
        auto* c = attributes.createNewChildElement ("clef");
        juce::String sign = "G";
        int line = 2;
        if (clef == "bass")
            sign = "F", line = 4;
        else if (clef == "alto")
            sign = "C", line = 3;
        else if (clef == "tenor")
            sign = "C", line = 4;
        else if (clef == "percussion")
            sign = "percussion", line = 0;
        c->createNewChildElement ("sign")->addTextElement (sign);
        if (line > 0)
            c->createNewChildElement ("line")->addTextElement (juce::String (line));
    }

    /** "100" for whole numbers, otherwise up to two decimals ("97.5"). */
    juce::String tempoText (double bpm)
    {
        auto text = juce::String (bpm, 2);
        while (text.containsChar ('.') && (text.endsWithChar ('0') || text.endsWithChar ('.')))
            text = text.dropLastCharacters (1);
        return text;
    }

    juce::String clefFromXml (const juce::XmlElement& clef)
    {
        const auto sign = clef.getChildElementAllSubText ("sign", {}).trim();
        const int line = clef.getChildElementAllSubText ("line", "0").getIntValue();
        if (sign == "F")
            return "bass";
        if (sign == "C")
            return line == 4 ? "tenor" : "alto";
        if (sign == "percussion")
            return "percussion";
        return "treble";
    }

    juce::Result writeCompressedScore (const juce::String& score, const juce::File& file)
    {
        const juce::String container = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<container><rootfiles>"
                                       "<rootfile full-path=\"score.musicxml\" media-type=\"application/vnd.recordare.musicxml+xml\"/>"
                                       "</rootfiles></container>\n";
        juce::ZipFile::Builder zip;
        for (const std::pair<juce::String, juce::String>& entry :
             {std::pair<juce::String, juce::String>{"META-INF/container.xml", container}, {"score.musicxml", score}})
        {
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (entry.second.toRawUTF8(), entry.second.getNumBytesAsUTF8(), true), 9,
                          entry.first, juce::Time::getCurrentTime());
        }

        juce::MemoryOutputStream archive;
        if (!zip.writeToStream (archive, nullptr) || !file.replaceWithData (archive.getData(), archive.getDataSize()))
            return juce::Result::fail ("Could not write " + file.getFullPathName());

        return juce::Result::ok();
    }
} // namespace

juce::Result exportMusicXml (const Project& project, const MusicXmlExportOptions& options, const juce::File& file)
{
    const auto channels = project.getChannels();
    ChannelPlayMap map;
    for (size_t i = 0; i < channels.size(); ++i)
        map[channels[i].getId()] = {(int) i, 0}; // written pitch, without the channel's transposition

    Pattern pattern;
    CompiledSequence seq;
    if (options.song)
        seq = compileSong (project, map, 0.0f);
    else
    {
        pattern = options.patternId.isNotEmpty() ? project.findPattern (options.patternId) : project.getCurrentPattern();
        if (!pattern.isValid())
            return juce::Result::fail ("Unknown pattern");
        seq = compilePattern (pattern, map, 0.0f);
    }

    const int num = juce::jmax (1, project.getTimeSigNumerator()), den = juce::jmax (1, project.getTimeSigDenominator());
    // bars: song mode follows the time signature changes, a pattern uses the project's own signature
    TimeSignatureMap meter;
    if (options.song)
        meter = TimeSignatureMap (project);
    else
    {
        auto onlyBase = Project::createDefault();
        onlyBase->setTimeSig (num, den, nullptr);
        meter = TimeSignatureMap (*onlyBase);
    }

    // Triplets: in bars made of quarter beats, each beat decides whether its notes sit closer to the straight grid or
    // to a triplet grid (eighth or 16th triplets); triplet beats are written with 3:2 note values.
    const juce::int64 grid = juce::jlimit<juce::int64> (kPpq / 16, kPpq, options.grid);
    auto beatStartOf = [&meter] (juce::int64 t) -> juce::int64
    {
        const auto& section = meter.sectionAt (t);
        if (section.barTicks() % kPpq != 0)
            return -1; // e.g. 6/8: no triplet detection
        const auto barStart = meter.barStartAt (t);
        return barStart + (t - barStart) / kPpq * kPpq;
    };
    auto distance = [] (juce::int64 offset, juce::int64 unit)
    {
        const auto r = offset % unit;
        return juce::jmin (r, unit - r);
    };

    std::vector<std::vector<PlainNote>> notes (channels.size());
    std::vector<std::map<juce::int64, juce::int64>> tripletBeats (channels.size()); // beat start -> triplet unit
    juce::int64 end = seq.length;
    {
        std::vector<std::map<juce::int64, std::vector<juce::int64>>> points (channels.size()); // beat -> offsets inside it
        for (auto& e : seq.events)
            if (e.isNoteOn() && e.channel >= 0 && e.channel < (int) channels.size())
                for (auto t : {e.tick, e.tick + e.length})
                    if (const auto beat = beatStartOf (t); beat >= 0 && t > beat)
                        points[(size_t) e.channel][beat].push_back (t - beat);
        for (size_t c = 0; c < channels.size(); ++c)
            for (auto& [beat, offsets] : points[c])
            {
                juce::int64 straight = 0, eighths = 0, sixteenths = 0;
                for (auto o : offsets)
                {
                    straight += distance (o, grid);
                    eighths += distance (o, kPpq / 3);
                    sixteenths += distance (o, kPpq / 6);
                }
                const auto tolerance = (juce::int64) offsets.size() * kPpq / 24; // a little human timing
                if (eighths < straight && eighths <= tolerance)
                    tripletBeats[c][beat] = kPpq / 3;
                else if (sixteenths < straight && sixteenths <= tolerance)
                    tripletBeats[c][beat] = kPpq / 6;
            }
    }

    for (auto& e : seq.events)
        if (e.isNoteOn() && e.channel >= 0 && e.channel < (int) channels.size())
        {
            const auto& triplets = tripletBeats[(size_t) e.channel];
            auto quantize = [&] (juce::int64 t)
            {
                const auto beat = beatStartOf (t);
                const auto it = beat >= 0 ? triplets.find (beat) : triplets.end();
                const auto unit = it != triplets.end() ? it->second : grid;
                const auto base = it != triplets.end() ? beat : (juce::int64) 0;
                return base + (t - base + unit / 2) / unit * unit;
            };
            const auto s = quantize (e.tick);
            const auto f = juce::jmax (s + kPpq / 6, quantize (e.tick + e.length));
            notes[(size_t) e.channel].push_back ({s, f, e.key, e.velocity / 127.0f});
            end = juce::jmax (end, f);
        }
    const juce::int64 numMeasures = juce::jmax ((juce::int64) 1, (juce::int64) meter.barAt (juce::jmax ((juce::int64) 0, end - 1)) + 1);

    juce::XmlElement score ("score-partwise");
    score.setAttribute ("version", "4.0");
    score.createNewChildElement ("work")
        ->createNewChildElement ("work-title")
        ->addTextElement (project.getName().isNotEmpty() ? project.getName() : juce::String ("SYNTRA"));
    score.createNewChildElement ("identification")
        ->createNewChildElement ("encoding")
        ->createNewChildElement ("software")
        ->addTextElement ("SYNTRA " SYNTRA_VERSION);
    auto* partList = score.createNewChildElement ("part-list");

    int partNumber = 0;
    for (size_t c = 0; c < channels.size(); ++c)
    {
        if (notes[c].empty())
            continue;
        const juce::String partId = "P" + juce::String (++partNumber);
        auto* scorePart = partList->createNewChildElement ("score-part");
        scorePart->setAttribute ("id", partId);
        scorePart->createNewChildElement ("part-name")->addTextElement (channels[c].getName());
        const InstrumentTransposition transposition = findTransposition (channels[c]);
        if (const int program = findGmProgram (channels[c]); program >= 0)
        {
            const juce::String instrumentId = partId + "-I1";
            auto* scoreInstrument = scorePart->createNewChildElement ("score-instrument");
            scoreInstrument->setAttribute ("id", instrumentId);
            scoreInstrument->createNewChildElement ("instrument-name")->addTextElement (channels[c].getName());
            auto* midi = scorePart->createNewChildElement ("midi-instrument");
            midi->setAttribute ("id", instrumentId);
            if (program >= kFirstDrumKit)
                midi->createNewChildElement ("midi-channel")->addTextElement ("10");
            midi->createNewChildElement ("midi-program")->addTextElement (juce::String (program % kFirstDrumKit + 1));
        }

        int fifths = 0;
        juce::String clef;
        if (pattern.isValid())
        {
            auto list = pattern.getNoteList (channels[c].getId(), false, nullptr);
            if (list.isValid())
            {
                fifths = list.getKeySig();
                clef = list.getClef();
            }
        }
        // the score shows written notes: transposing instruments get their own key and pitches
        fifths = shiftKeySignature (fifths, transposition.getWrittenFifthsShift());
        if (clef.isEmpty() || (!pattern.isValid()))
        {
            double sum = 0.0;
            for (auto& n : notes[c])
                sum += transposition.toWritten (n.key);
            clef = sum / (double) notes[c].size() < 57.0 ? "bass" : "treble";
        }
        const bool flats = fifths < 0;

        auto* part = score.createNewChildElement ("part");
        part->setAttribute ("id", partId);
        auto& partNotes = notes[c];

        for (juce::int64 m = 0; m < numMeasures; ++m)
        {
            const auto& section = meter.sectionForBar ((int) m);
            const juce::int64 measure = section.barTicks();
            const juce::int64 mStart = meter.tickOfBar ((int) m), mEnd = mStart + measure;
            auto* xmlMeasure = part->createNewChildElement ("measure");
            xmlMeasure->setAttribute ("number", (int) m + 1);
            if (m > 0 && section.bar == (int) m) // a time signature change starts here
            {
                auto* time = xmlMeasure->createNewChildElement ("attributes")->createNewChildElement ("time");
                time->createNewChildElement ("beats")->addTextElement (juce::String (section.numerator));
                time->createNewChildElement ("beat-type")->addTextElement (juce::String (section.denominator));
            }
            if (m == 0)
            {
                auto* attributes = xmlMeasure->createNewChildElement ("attributes");
                attributes->createNewChildElement ("divisions")->addTextElement (juce::String (kPpq));
                attributes->createNewChildElement ("key")->createNewChildElement ("fifths")->addTextElement (juce::String (fifths));
                auto* time = attributes->createNewChildElement ("time");
                time->createNewChildElement ("beats")->addTextElement (juce::String (num));
                time->createNewChildElement ("beat-type")->addTextElement (juce::String (den));
                addClef (*attributes, clef);
                if (transposition.isTransposing())
                {
                    auto* transpose = attributes->createNewChildElement ("transpose");
                    transpose->createNewChildElement ("diatonic")->addTextElement (juce::String (transposition.diatonic % 7));
                    transpose->createNewChildElement ("chromatic")->addTextElement (juce::String (transposition.chromatic % 12));
                    if (transposition.getOctaves() != 0)
                        transpose->createNewChildElement ("octave-change")->addTextElement (juce::String (transposition.getOctaves()));
                }
                if (partNumber == 1)
                {
                    auto* direction = xmlMeasure->createNewChildElement ("direction");
                    direction->setAttribute ("placement", "above");
                    auto* metronome = direction->createNewChildElement ("direction-type")->createNewChildElement ("metronome");
                    metronome->createNewChildElement ("beat-unit")->addTextElement ("quarter");
                    metronome->createNewChildElement ("per-minute")->addTextElement (tempoText (project.getBpm()));
                    direction->createNewChildElement ("sound")->setAttribute ("tempo", project.getBpm());
                }
            }

            // segment boundaries: every note start/end inside the measure
            std::set<juce::int64> bounds{mStart, mEnd};
            for (auto& n : partNotes)
            {
                if (n.start > mStart && n.start < mEnd)
                    bounds.insert (n.start);
                if (n.end > mStart && n.end < mEnd)
                    bounds.insert (n.end);
            }
            const auto& partTriplets = tripletBeats[c];
            for (auto& [beat, unit] : partTriplets) // a triplet beat is written on its own
                if (beat >= mStart && beat < mEnd)
                {
                    bounds.insert (beat);
                    bounds.insert (juce::jmin (mEnd, beat + kPpq));
                }
            auto tripletBeatOf = [&] (juce::int64 segStart) -> juce::int64
            {
                const auto beat = beatStartOf (segStart);
                return beat >= 0 && partTriplets.count (beat) > 0 ? beat : -1;
            };

            const std::vector<juce::int64> b (bounds.begin(), bounds.end());
            bool measureEmpty = true;
            for (auto& n : partNotes)
                measureEmpty = measureEmpty && !(n.start < mEnd && n.end > mStart);
            if (measureEmpty)
            {
                auto* rest = xmlMeasure->createNewChildElement ("note");
                rest->createNewChildElement ("rest")->setAttribute ("measure", "yes");
                rest->createNewChildElement ("duration")->addTextElement (juce::String (measure));
                rest->createNewChildElement ("voice")->addTextElement ("1");
                continue;
            }

            for (size_t i = 0; i + 1 < b.size(); ++i)
            {
                const auto segStart = b[i], segEnd = b[i + 1];
                std::map<int, std::pair<bool, bool>> chord; // key -> (tied from before, tied to after)
                float velocity = 0.0f;
                for (auto& n : partNotes)
                    if (n.start < segEnd && n.end > segStart)
                    {
                        auto& tie = chord[n.key];
                        tie.first = tie.first || n.start < segStart;
                        tie.second = tie.second || n.end > segEnd;
                        if (n.start == segStart)
                            velocity = juce::jmax (velocity, n.velocity);
                    }

                const auto tripletBeat = tripletBeatOf (segStart);
                const auto pieces = tripletBeat >= 0 ? splitTripletDuration (segEnd - segStart) : splitDuration (segEnd - segStart);
                for (size_t p = 0; p < pieces.size(); ++p)
                {
                    const auto& value = pieces[p];
                    // the triplet bracket opens on the beat's first note or rest and closes on its last
                    const bool bracketStart = tripletBeat >= 0 && segStart == tripletBeat && p == 0;
                    const bool bracketStop = tripletBeat >= 0 && segEnd == tripletBeat + kPpq && p + 1 == pieces.size();
                    auto addBracket = [&] (juce::XmlElement& element)
                    {
                        if (bracketStart)
                            notationsOf (element).createNewChildElement ("tuplet")->setAttribute ("type", "start");
                        if (bracketStop)
                            notationsOf (element).createNewChildElement ("tuplet")->setAttribute ("type", "stop");
                    };
                    if (chord.empty())
                    {
                        auto* rest = xmlMeasure->createNewChildElement ("note");
                        rest->createNewChildElement ("rest");
                        rest->createNewChildElement ("duration")->addTextElement (juce::String (value.ticks));
                        rest->createNewChildElement ("voice")->addTextElement ("1");
                        addValue (*rest, value);
                        addBracket (*rest);
                        continue;
                    }
                    bool first = true;
                    for (auto& [key, tie] : chord)
                    {
                        const bool tieStop = p > 0 || tie.first;
                        const bool tieStart = p + 1 < pieces.size() || tie.second;
                        auto* note = xmlMeasure->createNewChildElement ("note");
                        if (p == 0 && !tie.first && velocity > 0.0f)
                            note->setAttribute ("dynamics", juce::roundToInt (velocity * 127.0f / 90.0f * 100.0f));
                        if (!first)
                            note->createNewChildElement ("chord");
                        addPitch (*note, transposition.toWritten (key), flats);
                        note->createNewChildElement ("duration")->addTextElement (juce::String (value.ticks));
                        if (tieStop)
                            note->createNewChildElement ("tie")->setAttribute ("type", "stop");
                        if (tieStart)
                            note->createNewChildElement ("tie")->setAttribute ("type", "start");
                        note->createNewChildElement ("voice")->addTextElement ("1");
                        addValue (*note, value);
                        if (tieStop)
                            notationsOf (*note).createNewChildElement ("tied")->setAttribute ("type", "stop");
                        if (tieStart)
                            notationsOf (*note).createNewChildElement ("tied")->setAttribute ("type", "start");
                        if (first)
                            addBracket (*note); // on the first note of a chord only
                        first = false;
                    }
                }
            }
        }
    }

    if (partNumber == 0)
        return juce::Result::fail ("There are no notes to export");

    return writeScore (score, file);
}

juce::Result writeScore (const juce::XmlElement& score, const juce::File& file)
{
    juce::XmlElement::TextFormat format;
    format.dtd = "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" "
                 "\"http://www.musicxml.org/dtds/partwise.dtd\">";
    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create " + file.getParentDirectory().getFullPathName());
    if (file.hasFileExtension ("mxl"))
        return writeCompressedScore (score.toString (format), file);

    if (!score.writeTo (file, format))
        return juce::Result::fail ("Could not write " + file.getFullPathName());
    return juce::Result::ok();
}

// ---- import ---------------------------------------------------------------------------------------------------
namespace
{
    std::unique_ptr<juce::XmlElement> loadScore (const juce::File& file, juce::String& error)
    {
        if (file.hasFileExtension ("mxl"))
        {
            juce::ZipFile zip (file);
            juce::String rootPath;
            if (auto* entry = zip.getEntry ("META-INF/container.xml"))
                if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*entry)); in != nullptr)
                    if (auto container = juce::parseXML (in->readEntireStreamAsString()))
                        if (auto* rootfiles = container->getChildByName ("rootfiles"))
                            if (auto* root = rootfiles->getChildByName ("rootfile"))
                                rootPath = root->getStringAttribute ("full-path");
            for (int i = 0; i < zip.getNumEntries() && rootPath.isEmpty(); ++i)
            {
                const auto name = zip.getEntry (i)->filename;
                if (!name.startsWith ("META-INF") && (name.endsWithIgnoreCase (".xml") || name.endsWithIgnoreCase (".musicxml")))
                    rootPath = name;
            }
            auto* entry = zip.getEntry (rootPath);
            if (entry == nullptr)
            {
                error = "No score inside " + file.getFileName();
                return nullptr;
            }
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*entry));
            if (in == nullptr)
            {
                error = "Cannot read " + rootPath + " in " + file.getFileName();
                return nullptr;
            }
            return juce::parseXML (in->readEntireStreamAsString());
        }
        return juce::parseXML (file);
    }

    int stepToSemitone (const juce::String& step)
    {
        static const std::map<juce::String, int> steps{{"C", 0}, {"D", 2}, {"E", 4}, {"F", 5}, {"G", 7}, {"A", 9}, {"B", 11}};
        auto it = steps.find (step.trim().toUpperCase());
        return it != steps.end() ? it->second : 0;
    }

    struct ImportedPart
    {
        juce::String name;
        std::vector<PlainNote> notes;
        int fifths = 0;
        juce::String clef;
        int instrument = kUnknownInstrument;
    };
} // namespace

juce::Result importMusicXml (Project& project, const juce::File& file, const MusicXmlImportOptions& options, juce::UndoManager* um,
                             MusicXmlImportResult* result)
{
    juce::String error;
    auto score = loadScore (file, error);
    if (score == nullptr)
        return juce::Result::fail (error.isNotEmpty() ? error : "Not an XML file: " + file.getFileName());
    if (score->hasTagName ("score-timewise"))
        return juce::Result::fail ("Timewise MusicXML is not supported; export partwise MusicXML instead");
    if (!score->hasTagName ("score-partwise"))
        return juce::Result::fail (file.getFileName() + " is not a MusicXML score");

    auto processorType = options.processorType;
    if (processorType.isEmpty())
        for (auto& info : getBuiltins())
            if (info.kind == ProcessorKind::Instrument && processorType.isEmpty())
                processorType = makeBuiltinProcessorType (info.typeId);
    if (createProcessorForType (processorType) == nullptr)
        return juce::Result::fail ("Unknown processorType: " + processorType);

    MusicXmlImportResult r;
    std::map<juce::String, juce::String> partNames;
    std::map<juce::String, int> unpitchedKeys; // instrument id -> MIDI key (percussion)
    std::map<juce::String, int> partInstruments;
    if (auto* partList = score->getChildByName ("part-list"))
        for (auto* sp : partList->getChildWithTagNameIterator ("score-part"))
        {
            partNames[sp->getStringAttribute ("id")] = sp->getChildElementAllSubText ("part-name", {}).trim();
            if (const juce::XmlElement* midi = sp->getChildByName ("midi-instrument"); midi != nullptr)
            {
                const int program = midi->getChildElementAllSubText ("midi-program", "0").getIntValue() - 1;
                const bool isDrumKit = midi->getChildElementAllSubText ("midi-channel", "0").getIntValue() == 10;
                partInstruments[sp->getStringAttribute ("id")] =
                    isDrumKit ? kFirstDrumKit + juce::jmax (0, program) : juce::jlimit (kUnknownInstrument, kFirstDrumKit - 1, program);
            }
            for (auto* mi : sp->getChildWithTagNameIterator ("midi-instrument"))
                if (auto* u = mi->getChildByName ("midi-unpitched"))
                    unpitchedKeys[mi->getStringAttribute ("id")] = u->getAllSubText().getIntValue() - 1;
        }

    double bpm = 0.0;
    int timeNum = 0, timeDen = 0;
    std::map<int, std::pair<int, int>> timeChanges; // measure (0-based) -> (beats, beat-type)
    std::vector<ImportedPart> parts;
    int graceSkipped = 0;

    for (auto* part : score->getChildWithTagNameIterator ("part"))
    {
        ImportedPart ip;
        ip.name = partNames[part->getStringAttribute ("id")];
        const std::map<juce::String, int>::const_iterator instrument = partInstruments.find (part->getStringAttribute ("id"));
        ip.instrument = instrument != partInstruments.end() ? instrument->second : kUnknownInstrument;
        if (ip.name.isEmpty())
            ip.name = "Part " + juce::String ((int) parts.size() + 1);

        double divisions = 1.0;
        double measureStart = 0.0;      // ticks
        std::map<int, size_t> openTies; // key -> index of a note waiting for its tie stop
        bool firstAttributes = true;
        int measureIndex = -1;
        InstrumentTransposition transposition; // written -> sounding, from <transpose>

        for (auto* measure : part->getChildWithTagNameIterator ("measure"))
        {
            ++measureIndex;
            double cursor = 0.0, longest = 0.0, lastStart = 0.0;
            auto toTicks = [&] (double d) { return d * kPpq / divisions; };
            for (auto* el : measure->getChildIterator())
            {
                const auto tag = el->getTagName();
                if (tag == "attributes")
                {
                    if (auto d = el->getChildElementAllSubText ("divisions", {}).getDoubleValue(); d > 0.0)
                        divisions = d;
                    if (auto* transpose = el->getChildByName ("transpose"))
                    {
                        const int octaves = transpose->getChildElementAllSubText ("octave-change", "0").getIntValue();
                        transposition.chromatic = transpose->getChildElementAllSubText ("chromatic", "0").getIntValue() + 12 * octaves;
                        transposition.diatonic = transpose->getChildElementAllSubText ("diatonic", "0").getIntValue() + 7 * octaves;
                    }
                    if (firstAttributes)
                    {
                        if (auto* key = el->getChildByName ("key"))
                            ip.fifths =
                                shiftKeySignature (juce::jlimit (-7, 7, key->getChildElementAllSubText ("fifths", "0").getIntValue()),
                                                   -transposition.getWrittenFifthsShift());
                        if (auto* clef = el->getChildByName ("clef"))
                            ip.clef = clefFromXml (*clef);
                        if (auto* time = el->getChildByName ("time"); time != nullptr && timeNum == 0)
                        {
                            timeNum = time->getChildElementAllSubText ("beats", "0").getIntValue();
                            timeDen = time->getChildElementAllSubText ("beat-type", "0").getIntValue();
                        }
                        firstAttributes = false;
                    }
                    else if (auto* time = el->getChildByName ("time"); time != nullptr && parts.empty())
                    {
                        // a time signature change (taken from the first part; all parts share the bars)
                        const int beats = time->getChildElementAllSubText ("beats", "0").getIntValue();
                        const int beatType = time->getChildElementAllSubText ("beat-type", "0").getIntValue();
                        if (beats > 0 && beatType > 0 && measureIndex > 0)
                            timeChanges[measureIndex] = {beats, beatType};
                    }
                }
                else if (tag == "direction" || tag == "sound")
                {
                    auto* sound = tag == "sound" ? el : el->getChildByName ("sound");
                    if (sound != nullptr && bpm <= 0.0 && sound->hasAttribute ("tempo"))
                        bpm = sound->getDoubleAttribute ("tempo");
                }
                else if (tag == "backup")
                    cursor -= toTicks (el->getChildElementAllSubText ("duration", "0").getDoubleValue());
                else if (tag == "forward")
                {
                    cursor += toTicks (el->getChildElementAllSubText ("duration", "0").getDoubleValue());
                    longest = juce::jmax (longest, cursor);
                }
                else if (tag == "note")
                {
                    if (el->getChildByName ("grace") != nullptr)
                    {
                        ++graceSkipped;
                        continue;
                    }
                    const double duration = toTicks (el->getChildElementAllSubText ("duration", "0").getDoubleValue());
                    const bool isChord = el->getChildByName ("chord") != nullptr;
                    const double start = isChord ? lastStart : cursor;
                    if (!isChord)
                    {
                        lastStart = cursor;
                        cursor += duration;
                        longest = juce::jmax (longest, cursor);
                    }
                    if (el->getChildByName ("rest") != nullptr || el->getChildByName ("cue") != nullptr)
                        continue;

                    int key = -1;
                    if (auto* pitch = el->getChildByName ("pitch"))
                        key = (pitch->getChildElementAllSubText ("octave", "4").getIntValue() + 1) * 12 +
                              stepToSemitone (pitch->getChildElementAllSubText ("step", "C")) +
                              juce::roundToInt (pitch->getChildElementAllSubText ("alter", "0").getDoubleValue()) +
                              transposition.chromatic; // the sounding note of a transposing instrument
                    else if (auto* unpitched = el->getChildByName ("unpitched"))
                    {
                        if (auto* inst = el->getChildByName ("instrument");
                            inst != nullptr && unpitchedKeys.count (inst->getStringAttribute ("id")) > 0)
                            key = unpitchedKeys[inst->getStringAttribute ("id")];
                        else
                            key = (unpitched->getChildElementAllSubText ("display-octave", "4").getIntValue() + 1) * 12 +
                                  stepToSemitone (unpitched->getChildElementAllSubText ("display-step", "C"));
                    }
                    if (key < 0 || key > 127 || duration <= 0.0)
                        continue;

                    bool tieStart = false, tieStop = false;
                    for (auto* tie : el->getChildWithTagNameIterator ("tie"))
                    {
                        tieStart = tieStart || tie->getStringAttribute ("type") == "start";
                        tieStop = tieStop || tie->getStringAttribute ("type") == "stop";
                    }

                    const auto absStart = (juce::int64) std::llround (measureStart + start);
                    const auto absEnd = (juce::int64) std::llround (measureStart + start + duration);
                    auto open = openTies.find (key);
                    if (tieStop && open != openTies.end() && std::abs (ip.notes[open->second].end - absStart) <= 2)
                    {
                        ip.notes[open->second].end = absEnd;
                        if (!tieStart)
                            openTies.erase (open);
                        continue;
                    }
                    const float velocity =
                        el->hasAttribute ("dynamics")
                            ? (float) juce::jlimit (0.05, 1.0, el->getDoubleAttribute ("dynamics") / 100.0 * 90.0 / 127.0)
                            : 90.0f / 127.0f;
                    ip.notes.push_back ({absStart, absEnd, key, velocity});
                    if (tieStart)
                        openTies[key] = ip.notes.size() - 1;
                    else if (open != openTies.end())
                        openTies.erase (open);
                }
            }
            measureStart += longest;
        }
        parts.push_back (std::move (ip));
    }

    if (graceSkipped > 0)
        r.warnings.add (juce::String (graceSkipped) + " grace notes were skipped");
    if (std::all_of (parts.begin(), parts.end(), [] (const ImportedPart& p) { return p.notes.empty(); }))
        return juce::Result::fail ("The score has no notes");

    if (options.applyTempo)
    {
        if (bpm > 0.0)
            project.setBpm (bpm, um);
        if (timeNum > 0 && timeDen > 0)
            project.setTimeSig (timeNum, timeDen, um);
        for (auto& [bar, sig] : timeChanges)
            project.setTimeSigAt (bar, sig.first, sig.second, um);
    }

    if (auto* work = score->getChildByName ("work"))
        r.title = work->getChildElementAllSubText ("work-title", {}).trim();
    if (r.title.isEmpty())
        r.title = score->getChildElementAllSubText ("movement-title", {}).trim();
    auto pattern = project.addPattern (r.title.isNotEmpty() ? r.title : file.getFileNameWithoutExtension(), um);
    r.patternId = pattern.getId();
    juce::int64 end = 0;
    for (auto& ip : parts)
    {
        if (ip.notes.empty())
            continue;
        auto ch = project.addChannel (ip.name, processorType, um);
        r.channelIds.add (ch.getId());
        r.instruments.push_back (ip.instrument == kUnknownInstrument && ip.clef == "percussion" ? kFirstDrumKit : ip.instrument);
        auto list = pattern.getNoteList (ch.getId(), true, um);
        list.setKeySig (ip.fifths, um);
        if (ip.clef.isNotEmpty())
            list.setClef (ip.clef, um);
        for (auto& n : ip.notes)
        {
            list.addNote (n.start, juce::jmax ((juce::int64) 1, n.end - n.start), n.key, n.velocity, um);
            end = juce::jmax (end, n.end);
            ++r.numNotes;
        }
    }

    const juce::int64 bar = (juce::int64) kPpq * project.getTimeSigNumerator() * 4 / juce::jmax (1, project.getTimeSigDenominator());
    pattern.setLengthTicks (juce::jmax (bar, ((end + bar - 1) / bar) * bar), um);
    project.setCurrentPattern (pattern.getId());
    if (result != nullptr)
        *result = r;
    return juce::Result::ok();
}
} // namespace syntra::io
