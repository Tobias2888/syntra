#include "io/MusicXml.h"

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

    const juce::int64 grid = juce::jlimit<juce::int64> (kPpq / 16, kPpq, options.grid);
    auto quantize = [grid] (juce::int64 t) { return (t + grid / 2) / grid * grid; };
    std::vector<std::vector<PlainNote>> notes (channels.size());
    juce::int64 end = seq.length;
    for (auto& e : seq.events)
        if (e.isNoteOn() && e.channel >= 0 && e.channel < (int) channels.size())
        {
            const auto s = quantize (e.tick);
            const auto f = juce::jmax (s + grid, quantize (e.tick + e.length));
            notes[(size_t) e.channel].push_back ({s, f, e.key, e.velocity / 127.0f});
            end = juce::jmax (end, f);
        }

    const int num = juce::jmax (1, project.getTimeSigNumerator()), den = juce::jmax (1, project.getTimeSigDenominator());
    const juce::int64 measure = (juce::int64) kPpq * 4 * num / den;
    const juce::int64 numMeasures = juce::jmax ((juce::int64) 1, (end + measure - 1) / measure);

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
        if (clef.isEmpty() || (!pattern.isValid()))
        {
            double sum = 0.0;
            for (auto& n : notes[c])
                sum += n.key;
            clef = sum / (double) notes[c].size() < 57.0 ? "bass" : "treble";
        }
        const bool flats = fifths < 0;

        auto* part = score.createNewChildElement ("part");
        part->setAttribute ("id", partId);
        auto& partNotes = notes[c];

        for (juce::int64 m = 0; m < numMeasures; ++m)
        {
            const juce::int64 mStart = m * measure, mEnd = mStart + measure;
            auto* xmlMeasure = part->createNewChildElement ("measure");
            xmlMeasure->setAttribute ("number", (int) m + 1);
            if (m == 0)
            {
                auto* attributes = xmlMeasure->createNewChildElement ("attributes");
                attributes->createNewChildElement ("divisions")->addTextElement (juce::String (kPpq));
                attributes->createNewChildElement ("key")->createNewChildElement ("fifths")->addTextElement (juce::String (fifths));
                auto* time = attributes->createNewChildElement ("time");
                time->createNewChildElement ("beats")->addTextElement (juce::String (num));
                time->createNewChildElement ("beat-type")->addTextElement (juce::String (den));
                addClef (*attributes, clef);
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

                const auto pieces = splitDuration (segEnd - segStart);
                for (size_t p = 0; p < pieces.size(); ++p)
                {
                    const auto& value = pieces[p];
                    if (chord.empty())
                    {
                        auto* rest = xmlMeasure->createNewChildElement ("note");
                        rest->createNewChildElement ("rest");
                        rest->createNewChildElement ("duration")->addTextElement (juce::String (value.ticks));
                        rest->createNewChildElement ("voice")->addTextElement ("1");
                        rest->createNewChildElement ("type")->addTextElement (value.type);
                        if (value.dotted)
                            rest->createNewChildElement ("dot");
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
                        first = false;
                        addPitch (*note, key, flats);
                        note->createNewChildElement ("duration")->addTextElement (juce::String (value.ticks));
                        if (tieStop)
                            note->createNewChildElement ("tie")->setAttribute ("type", "stop");
                        if (tieStart)
                            note->createNewChildElement ("tie")->setAttribute ("type", "start");
                        note->createNewChildElement ("voice")->addTextElement ("1");
                        note->createNewChildElement ("type")->addTextElement (value.type);
                        if (value.dotted)
                            note->createNewChildElement ("dot");
                        if (tieStop || tieStart)
                        {
                            auto* notations = note->createNewChildElement ("notations");
                            if (tieStop)
                                notations->createNewChildElement ("tied")->setAttribute ("type", "stop");
                            if (tieStart)
                                notations->createNewChildElement ("tied")->setAttribute ("type", "start");
                        }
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

        for (auto* measure : part->getChildWithTagNameIterator ("measure"))
        {
            double cursor = 0.0, longest = 0.0, lastStart = 0.0;
            auto toTicks = [&] (double d) { return d * kPpq / divisions; };
            for (auto* el : measure->getChildIterator())
            {
                const auto tag = el->getTagName();
                if (tag == "attributes")
                {
                    if (auto d = el->getChildElementAllSubText ("divisions", {}).getDoubleValue(); d > 0.0)
                        divisions = d;
                    if (firstAttributes)
                    {
                        if (auto* key = el->getChildByName ("key"))
                            ip.fifths = juce::jlimit (-7, 7, key->getChildElementAllSubText ("fifths", "0").getIntValue());
                        if (auto* clef = el->getChildByName ("clef"))
                            ip.clef = clefFromXml (*clef);
                        if (auto* time = el->getChildByName ("time"); time != nullptr && timeNum == 0)
                        {
                            timeNum = time->getChildElementAllSubText ("beats", "0").getIntValue();
                            timeDen = time->getChildElementAllSubText ("beat-type", "0").getIntValue();
                        }
                        firstAttributes = false;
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
                              juce::roundToInt (pitch->getChildElementAllSubText ("alter", "0").getDoubleValue());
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
