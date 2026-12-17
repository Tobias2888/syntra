#include "io/MidiFile.h"

#include "engine/ProcessorRegistry.h"
#include "engine/Sequence.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <map>

namespace syntra::io
{
juce::Result exportMidiFile (const Project& project, const MidiExportOptions& options, const juce::File& file)
{
    const auto channels = project.getChannels();
    ChannelPlayMap map;
    for (size_t i = 0; i < channels.size(); ++i)
        map[channels[i].getId()] = {(int) i, juce::roundToInt (channels[i].getPitch())};

    CompiledSequence seq;
    if (options.song)
    {
        seq = compileSong (project, map, project.getSwing());
    }
    else
    {
        auto pattern = options.patternId.isNotEmpty() ? project.findPattern (options.patternId) : project.getCurrentPattern();
        if (!pattern.isValid())
            return juce::Result::fail ("Unknown pattern");
        seq = compilePattern (pattern, map, project.getSwing());
    }

    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (kPpq);

    juce::MidiMessageSequence conductor;
    auto name = juce::MidiMessage::textMetaEvent (3, project.getName().isNotEmpty() ? project.getName() : juce::String ("SYNTRA"));
    conductor.addEvent (name, 0);
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / project.getBpm())), 0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (project.getTimeSigNumerator(), project.getTimeSigDenominator()), 0);
    const TimeSignatureMap meter (project);
    if (options.song)
        for (auto& section : meter.getSections())
            if (section.startTick > 0)
                conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (section.numerator, section.denominator),
                                    (double) section.startTick);
    conductor.addEvent (juce::MidiMessage::endOfTrack(), (double) seq.length);
    midi.addTrack (conductor);

    for (size_t i = 0; i < channels.size(); ++i)
    {
        juce::MidiMessageSequence track;
        for (auto& e : seq.events)
        {
            if (e.channel != (int) i)
                continue;
            if (e.isNoteOn())
                track.addEvent (juce::MidiMessage::noteOn (1, e.key, (juce::uint8) e.velocity), (double) e.tick);
            else if (e.isNoteOff())
                track.addEvent (juce::MidiMessage::noteOff (1, e.key, (juce::uint8) e.velocity), (double) e.tick);
        }
        if (track.getNumEvents() == 0)
            continue;
        track.addEvent (juce::MidiMessage::textMetaEvent (3, channels[i].getName()), 0);
        track.sort();
        track.addEvent (juce::MidiMessage::endOfTrack(), juce::jmax ((double) seq.length, track.getEndTime()));
        midi.addTrack (track);
    }

    if (!file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create " + file.getParentDirectory().getFullPathName());
    juce::TemporaryFile temp (file);
    {
        juce::FileOutputStream out (temp.getFile());
        if (!out.openedOk() || !midi.writeTo (out, 1))
            return juce::Result::fail ("Could not write " + file.getFullPathName());
    }
    if (!temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not replace " + file.getFullPathName());
    return juce::Result::ok();
}

juce::Result importMidiFile (Project& project, const juce::File& file, const MidiImportOptions& options, juce::UndoManager* um,
                             MidiImportResult* result)
{
    juce::FileInputStream in (file);
    if (!in.openedOk())
        return juce::Result::fail ("Could not open " + file.getFullPathName());

    juce::MidiFile midi;
    int fileType = 1;
    if (!midi.readFrom (in, true, &fileType))
        return juce::Result::fail ("Not a valid MIDI file: " + file.getFileName());
    const int ppq = midi.getTimeFormat();
    if (ppq <= 0)
        return juce::Result::fail ("SMPTE-timed MIDI files are not supported");
    const auto toTicks = [ppq] (double t) { return (juce::int64) std::llround (t * kPpq / ppq); };

    auto processorType = options.processorType;
    if (processorType.isEmpty())
        for (auto& info : getBuiltins())
            if (info.kind == ProcessorKind::Instrument && processorType.isEmpty())
                processorType = makeBuiltinProcessorType (info.typeId);
    if (createProcessorForType (processorType) == nullptr)
        return juce::Result::fail ("Unknown processorType: " + processorType);

    // Tempo and time signature: the first ones in the file
    double bpm = 0.0;
    int num = 0, den = 0;
    std::map<juce::int64, std::pair<int, int>> signatures; // tick -> (num, den); later ones become time signature changes
    for (int t = 0; t < midi.getNumTracks(); ++t)
        for (auto* ev : *midi.getTrack (t))
        {
            const auto& m = ev->message;
            if (bpm == 0.0 && m.isTempoMetaEvent() && m.getTempoSecondsPerQuarterNote() > 0.0)
                bpm = std::round (60000.0 / m.getTempoSecondsPerQuarterNote()) / 1000.0;
            if (m.isTimeSignatureMetaEvent())
            {
                int n = 0, d = 0;
                m.getTimeSignatureInfo (n, d);
                if (n > 0 && d > 0)
                    signatures[toTicks (m.getTimeStamp())] = {n, d};
            }
        }
    if (!signatures.empty() && signatures.begin()->first == 0)
        std::tie (num, den) = signatures.begin()->second;

    // Group notes: per track, and per MIDI channel when everything is in one track (type 0)
    struct Group
    {
        juce::String name;
        int midiChannel = 0;
        int program = kUnknownInstrument;
        std::vector<std::tuple<juce::int64, juce::int64, int, float, float>> notes; // start, length, key, velocity, release
    };
    std::map<std::pair<int, int>, Group> groups;
    const bool splitByChannel = midi.getNumTracks() == 1;

    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*midi.getTrack (t));
        seq.updateMatchedPairs();
        juce::String trackName;
        for (auto* ev : seq)
            if (ev->message.isTrackNameEvent() && trackName.isEmpty())
                trackName = ev->message.getTextFromTextMetaEvent().trim();

        std::map<int, int> channelPrograms;
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto* ev = seq.getEventPointer (i);
            if (ev->message.isProgramChange())
            {
                channelPrograms[ev->message.getChannel()] = ev->message.getProgramChangeNumber();
            }
            if (!ev->message.isNoteOn())
                continue;
            const int ch = ev->message.getChannel();
            auto& g = groups[{t, splitByChannel ? ch : 0}];
            g.midiChannel = ch;
            const std::map<int, int>::const_iterator program = channelPrograms.find (ch);
            if (g.notes.empty())
            {
                const int number = program != channelPrograms.end() ? program->second : kUnknownInstrument;
                g.program = ch == 10 ? kFirstDrumKit + juce::jmax (0, number) : number;
            }
            if (g.name.isEmpty())
                g.name = trackName.isNotEmpty() && !splitByChannel ? trackName
                                                                   : (ch == 10 ? juce::String ("Drums") : "MIDI " + juce::String (ch));
            const auto start = toTicks (ev->message.getTimeStamp());
            const double offTime =
                ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() : ev->message.getTimeStamp() + ppq / 4.0;
            const auto length = juce::jmax ((juce::int64) 1, toTicks (offTime) - start);
            const float release = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getFloatVelocity() : 0.5f;
            g.notes.emplace_back (start, length, ev->message.getNoteNumber(), ev->message.getFloatVelocity(), release);
        }
    }

    if (groups.empty())
        return juce::Result::fail ("The MIDI file contains no notes");

    if (options.applyTempo)
    {
        if (bpm > 0.0)
            project.setBpm (bpm, um);
        if (num > 0 && den > 0)
            project.setTimeSig (num, den, um);
        // changes later in the file, at the bar they fall on (bars counted with the signatures before them)
        for (auto& [tick, sig] : signatures)
        {
            if (tick <= 0)
                continue;
            const TimeSignatureMap map (project);
            const int bar = map.barAt (tick);
            if (map.tickOfBar (bar) == tick)
                project.setTimeSigAt (bar, sig.first, sig.second, um);
        }
    }

    auto pattern = project.addPattern (file.getFileNameWithoutExtension(), um);
    MidiImportResult r;
    r.patternId = pattern.getId();
    r.bpm = project.getBpm();
    juce::int64 end = 0;
    for (auto& [key, g] : groups)
    {
        auto ch = project.addChannel (g.name, processorType, um);
        r.channelIds.add (ch.getId());
        r.instruments.push_back (g.program);
        auto list = pattern.getNoteList (ch.getId(), true, um);
        for (auto& [start, length, noteKey, velocity, release] : g.notes)
        {
            list.addNote (start, length, noteKey, velocity, um).setRelease (release, um);
            end = juce::jmax (end, start + length);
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
