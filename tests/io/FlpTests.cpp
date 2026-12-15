#include "engine/ProcessorRegistry.h"
#include "io/Flp.h"
#include "io/ProjectFile.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
/** Writes FLP events the way FL Studio does (id, then 1/2/4 bytes or a varint length + data). */
struct FlpBuilder
{
    juce::MemoryOutputStream events;

    void byteEvent (int id, int v) { events.writeByte ((char) id), events.writeByte ((char) v); }
    void wordEvent (int id, int v) { events.writeByte ((char) id), events.writeShort ((short) v); }
    void dwordEvent (int id, juce::uint32 v) { events.writeByte ((char) id), events.writeInt ((int) v); }
    void dataEvent (int id, const juce::MemoryBlock& data)
    {
        events.writeByte ((char) id);
        auto n = data.getSize();
        do
        {
            auto b = (juce::uint8) (n & 0x7f);
            n >>= 7;
            events.writeByte ((char) (b | (n > 0 ? 0x80 : 0)));
        } while (n > 0);
        events.write (data.getData(), data.getSize());
    }
    void textEvent (int id, const juce::String& s) // UTF-16LE, zero terminated (FL 11.5+)
    {
        juce::MemoryOutputStream m;
        for (auto c : s)
            m.writeShort ((short) c);
        m.writeShort (0);
        dataEvent (id, m.getMemoryBlock());
    }
    void asciiEvent (int id, const juce::String& s)
    {
        juce::MemoryBlock b (s.toRawUTF8(), s.getNumBytesAsUTF8() + 1);
        dataEvent (id, b);
    }

    juce::MemoryBlock build (int ppq)
    {
        juce::MemoryOutputStream out;
        out.write ("FLhd", 4);
        out.writeInt (6);
        out.writeShort (0);
        out.writeShort (3);
        out.writeShort ((short) ppq);
        out.write ("FLdt", 4);
        out.writeInt ((int) events.getDataSize());
        out.write (events.getData(), events.getDataSize());
        return out.getMemoryBlock();
    }
};

juce::MemoryBlock notes (std::initializer_list<std::array<int, 5>> list) // position, channel, length, key, velocity
{
    juce::MemoryOutputStream m;
    for (auto& n : list)
    {
        m.writeInt (n[0]);
        m.writeShort (n[1] == 0 ? 8 : 0); // flags: slide on channel 0's notes
        m.writeShort ((short) n[1]);
        m.writeInt (n[2]);
        m.writeShort ((short) n[3]);
        m.writeShort (0);         // group
        m.writeByte ((char) 120); // fine pitch (centre)
        m.writeByte (0);
        m.writeByte ((char) 64);   // release
        m.writeByte (0);           // MIDI channel
        m.writeByte ((char) 96);   // pan: right of centre
        m.writeByte ((char) n[4]); // velocity
        m.writeByte ((char) 128), m.writeByte ((char) 128);
    }
    return m.getMemoryBlock();
}

juce::MemoryBlock playlistItem (int position, int patternOrChannel, bool isPattern, int length, int track)
{
    juce::MemoryOutputStream m;
    m.writeInt (position);
    m.writeShort ((short) 20480);
    m.writeShort ((short) (isPattern ? 20480 + patternOrChannel : patternOrChannel));
    m.writeInt (length);
    m.writeShort ((short) (499 - track));
    m.writeShort (0);
    m.writeByte (120), m.writeByte (0);
    m.writeShort (64);
    m.writeByte (64), m.writeByte (100), m.writeByte ((char) 128), m.writeByte ((char) 128);
    m.writeFloat (-1.0f), m.writeFloat (-1.0f);
    return m.getMemoryBlock();
}
} // namespace

TEST_CASE ("FLP import reads tempo, channels, patterns, playlist and mixer", "[io][flp]")
{
    registerCoreBuiltins();
    juce::TemporaryFile folder;
    folder.getFile().createDirectory();
    const auto sample = folder.getFile().getChildFile ("Samples").getChildFile ("kick.wav");
    sample.getParentDirectory().createDirectory();
    REQUIRE (sample.replaceWithText ("not really audio"));

    FlpBuilder f;
    f.asciiEvent (199, "20.8.4.2576");
    f.dwordEvent (156, 128500); // 128.5 BPM
    f.byteEvent (17, 3), f.byteEvent (18, 4);
    f.textEvent (194, "My Beat");

    f.wordEvent (64, 0); // channel 0: sampler, sample given as a Windows path -> found next to the project by name
    f.byteEvent (21, 0);
    f.textEvent (203, "Kick");
    f.textEvent (196, "C:\\Users\\someone\\Samples\\kick.wav");
    f.byteEvent (22, 2);
    {
        juce::MemoryOutputStream levels;
        levels.writeInt (3200), levels.writeInt (5000); // pan 3200 of 0..12800 = half left
        f.dataEvent (219, levels.getMemoryBlock());
    }
    f.wordEvent (64, 1); // channel 1: a plugin
    f.byteEvent (21, 4);
    f.textEvent (201, "Fruity Wrapper");
    f.textEvent (203, "Lead");
    f.byteEvent (22, 40); // beyond the default inserts
    f.wordEvent (64, 2);  // channel 2: an audio clip's sample
    f.byteEvent (21, 2);
    f.textEvent (203, "Loop");
    f.textEvent (196, sample.getFullPathName());
    f.wordEvent (64, 3); // channel 3: automation clip
    f.byteEvent (21, 5);
    f.textEvent (203, "Cutoff automation");

    f.wordEvent (65, 1);
    f.textEvent (193, "Beat");
    f.dataEvent (224, notes ({{0, 0, 48, 36, 100}, {96, 0, 48, 38, 128}}));
    f.wordEvent (65, 2);
    f.dataEvent (224, notes ({{0, 1, 384, 60, 64}}));
    f.wordEvent (65, 3); // empty, unused pattern: not imported

    f.wordEvent (99, 0); // arrangement 0
    {
        juce::MemoryOutputStream items;
        for (auto& item : {playlistItem (0, 1, true, 384, 0), playlistItem (384, 2, true, 384, 1), playlistItem (0, 2, false, 768, 20)})
            items.write (item.getData(), item.getSize());
        f.dataEvent (233, items.getMemoryBlock());
    }
    for (int t = 1; t <= 3; ++t)
    {
        juce::MemoryOutputStream track;
        track.writeInt (t), track.writeInt (0), track.writeInt (0), track.writeByte (t == 3 ? 0 : 1);
        f.dataEvent (238, track.getMemoryBlock());
        f.textEvent (239, "T" + juce::String (t));
    }
    f.wordEvent (99, 1); // a second arrangement is ignored
    f.dataEvent (233, playlistItem (0, 1, true, 96, 5));

    // mixer: insert 2 named "Drums" at -6 dB-ish, panned left
    {
        juce::MemoryOutputStream params;
        for (auto [id, msg] : {std::pair<int, int>{192, 5000}, {193, -6400}})
        {
            params.writeInt (0), params.writeByte ((char) id), params.writeByte (0);
            params.writeShort ((short) (2 << 6)), params.writeInt (msg);
        }
        f.dataEvent (225, params.getMemoryBlock());
    }
    for (int i = 0; i < 3; ++i)
    {
        if (i == 2)
            f.textEvent (204, "Drums");
        f.dwordEvent (147, (juce::uint32) -1);
    }

    const auto flp = folder.getFile().getChildFile ("beat.flp");
    REQUIRE (flp.replaceWithData (f.build (96).getData(), f.build (96).getSize()));

    juce::String error;
    io::FlpImportResult r;
    auto project = io::importFlp (flp, error, &r);
    REQUIRE (project != nullptr);
    CHECK (r.flVersion == "20.8.4.2576");
    CHECK (project->getName() == "My Beat");
    CHECK (project->getBpm() == 128.5);
    CHECK (project->getTimeSigNumerator() == 3);
    CHECK (r.numChannels == 2);
    CHECK (r.numPatterns == 2);
    CHECK (r.numNotes == 3);
    CHECK (r.numClips == 3);
    CHECK (r.log.joinIntoString ("\n").contains ("Cutoff automation"));
    CHECK (r.log.joinIntoString ("\n").contains ("Fruity Wrapper"));

    auto channels = project->getChannels();
    REQUIRE (channels.size() == 2);
    CHECK (channels[0].getName() == "Kick");
    CHECK (channels[0].getMixerInsert() == 2);
    CHECK (std::abs (channels[0].getVolume() - 0.4f) < 1.0e-4f);
    CHECK (std::abs (channels[0].getPan() + 0.5f) < 1.0e-4f);
    if (findBuiltin ("sampler") != nullptr)
        CHECK (channels[0].getProcessorType() == "builtin:sampler");
    CHECK (channels[1].getName() == "Lead");
    CHECK (channels[1].getMixerInsert() == 40);
    CHECK (project->getInsert (40).isValid());

    auto patterns = project->getPatterns();
    REQUIRE (patterns.size() == 2);
    CHECK (patterns[0].getName() == "Beat");
    auto beat = patterns[0].getNoteList (channels[0].getId(), false, nullptr).getNotes();
    REQUIRE (beat.size() == 2);
    CHECK (beat[1].getStart() == 960); // PPQ 96 -> 960
    CHECK (beat[1].getLength() == 480);
    CHECK (beat[1].getKey() == 38);
    CHECK (beat[1].getVelocity() == 1.0f);
    CHECK (beat[0].isSlide());
    CHECK (std::abs (beat[0].getPan() - 0.5f) < 1.0e-4f);
    CHECK (patterns[0].getLengthTicks() == 3 * 960); // one bar of 3/4

    auto clips = project->getClips();
    REQUIRE (clips.size() == 3);
    CHECK (clips[0].getKind() == "pattern");
    CHECK (clips[1].getStart() == 3840);
    CHECK (clips[1].getTrack() == 1);
    CHECK (clips[2].getKind() == "audio");
    CHECK (clips[2].getTrack() == 20);
    CHECK (project->findAudioFile (clips[2].getRefId()).getPath() == sample.getFullPathName());
    CHECK ((int) project->getTracks().size() >= 21);
    CHECK (project->getTracks()[1].getName() == "T2");
    CHECK (project->getTracks()[2].isMuted());

    CHECK (project->getInsert (2).getName() == "Drums");
    CHECK (std::abs (project->getInsert (2).getVolume() - 0.4f) < 1.0e-4f);
    CHECK (project->getInsert (2).getPan() == -1.0f);

    // loadProject accepts .flp files
    auto loaded = io::loadProject (flp, error);
    REQUIRE (loaded != nullptr);
    CHECK (loaded->getChannels().size() == 2);
}

TEST_CASE ("FLP import rejects other files", "[io][flp]")
{
    juce::String error;
    juce::MemoryBlock junk ("hello world, not an flp at all", 30);
    CHECK (io::importFlp (junk, "x", error) == nullptr);
    CHECK (error.contains ("FL Studio"));

    // a cut-off file still imports what is there
    FlpBuilder f;
    f.asciiEvent (199, "21.0.0.1");
    f.dwordEvent (156, 90000);
    auto data = f.build (96);
    data.append ("\xd0\x7f", 2); // a data event that claims 127 bytes but ends
    juce::MemoryOutputStream fixed;
    fixed.write (data.getData(), data.getSize());
    auto bytes = fixed.getMemoryBlock();
    // patch the data size so the truncated event is inside the chunk
    const auto size = (juce::uint32) (bytes.getSize() - 22);
    std::memcpy (static_cast<char*> (bytes.getData()) + 18, &size, 4);
    io::FlpImportResult r;
    auto project = io::importFlp (bytes, "cut", error, &r);
    REQUIRE (project != nullptr);
    CHECK (project->getBpm() == 90.0);
    CHECK (r.log.joinIntoString ("\n").contains ("ends in the middle"));
}

TEST_CASE ("Projects are never saved over an FLP", "[io][flp]")
{
    auto project = Project::createDefault();
    juce::TemporaryFile flp (".flp");
    CHECK (io::saveProject (*project, flp.getFile()).failed());
}

TEST_CASE ("FLP export writes what the import reads back", "[io][flp]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setName ("Exported", nullptr);
    project->setBpm (123.0, nullptr);
    auto kick = project->addChannel ("Kick", "builtin:testtone", nullptr);
    const juce::String umlautName (juce::CharPointer_UTF8 ("B\xc3\xa4ss")); // non-ASCII name
    auto bass = project->addChannel (umlautName, "builtin:testtone", nullptr);
    kick.setMixerInsert (3, nullptr);
    kick.setVolume (0.4f, nullptr);
    bass.setPan (-0.5f, nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setName ("Groove", nullptr);
    pattern.getNoteList (kick.getId(), true, nullptr).addNote (0, 240, 36, 1.0f, nullptr);
    auto note = pattern.getNoteList (bass.getId(), true, nullptr).addNote (960, 480, 40, 0.5f, nullptr);
    note.setSlide (true, nullptr);
    note.setPan (0.25f, nullptr);
    project->addClip ("pattern", pattern.getId(), 2, 3840, 3840, nullptr);

    juce::TemporaryFile file (".flp");
    io::FlpExportResult exported;
    REQUIRE (io::exportFlp (*project, file.getFile(), &exported).wasOk());
    CHECK (exported.log.joinIntoString ("\n").contains ("empty FL Sampler"));

    juce::String error;
    io::FlpImportResult r;
    auto back = io::importFlp (file.getFile(), error, &r);
    REQUIRE (back != nullptr);
    CHECK (back->getName() == "Exported");
    CHECK (back->getBpm() == 123.0);
    auto channels = back->getChannels();
    REQUIRE (channels.size() == 2);
    CHECK (channels[1].getName() == umlautName);
    CHECK (channels[0].getMixerInsert() == 3);
    CHECK (std::abs (channels[0].getVolume() - 0.4f) < 1.0e-3f);
    CHECK (std::abs (channels[1].getPan() + 0.5f) < 1.0e-3f);
    auto patterns = back->getPatterns();
    REQUIRE (patterns.size() == 1);
    CHECK (patterns[0].getName() == "Groove");
    auto bassNotes = patterns[0].getNoteList (channels[1].getId(), false, nullptr).getNotes();
    REQUIRE (bassNotes.size() == 1);
    CHECK (bassNotes[0].getStart() == 960);
    CHECK (bassNotes[0].getLength() == 480);
    CHECK (bassNotes[0].getKey() == 40);
    CHECK (bassNotes[0].isSlide());
    CHECK (std::abs (bassNotes[0].getVelocity() - 0.5f) < 0.01f);
    CHECK (std::abs (bassNotes[0].getPan() - 0.25f) < 0.02f);
    auto clips = back->getClips();
    REQUIRE (clips.size() == 1);
    CHECK (clips[0].getStart() == 3840);
    CHECK (clips[0].getTrack() == 2);
}

TEST_CASE ("FLP export writes the events FL Studio files always have", "[io][flp]")
{
    // Found by reading our files with PyFLP: without a channel group, a GroupNum per channel, the 500 track records
    // and the closing "current arrangement" event, readers drop channels or the whole playlist.
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Kick", "builtin:testtone", nullptr);
    project->getCurrentPattern().getNoteList (ch.getId(), true, nullptr).addNote (0, 240, 36, 1.0f, nullptr);
    project->addClip ("pattern", project->getCurrentPattern().getId(), 0, 0, 3840, nullptr);
    project->getTracks()[1].setMuted (true, nullptr);

    juce::TemporaryFile file (".flp");
    REQUIRE (io::exportFlp (*project, file.getFile()).wasOk());
    juce::MemoryBlock data;
    REQUIRE (file.getFile().loadFileAsData (data));

    std::map<int, int> counts;
    std::vector<juce::MemoryBlock> tracks;
    const auto* b = static_cast<const juce::uint8*> (data.getData());
    size_t pos = 22;
    while (pos < data.getSize())
    {
        const int id = b[pos++];
        size_t n = id < 64 ? 1 : id < 128 ? 2 : id < 192 ? 4 : 0;
        if (id >= 192)
            for (int shift = 0;; shift += 7)
            {
                const auto v = b[pos++];
                n |= (size_t) (v & 0x7f) << shift;
                if ((v & 0x80) == 0)
                    break;
            }
        if (id == 238)
            tracks.emplace_back (b + pos, n);
        ++counts[id];
        pos += n;
    }
    CHECK (pos == data.getSize());
    CHECK (counts[231] == 1); // channel group
    CHECK (counts[145] == 1); // the channel's group number
    CHECK (counts[233] == 1); // playlist
    CHECK (counts[100] == 1); // current arrangement
    REQUIRE (tracks.size() == 500);
    CHECK (tracks[0].getSize() == 66);
    CHECK (static_cast<const juce::uint8*> (tracks[1].getData())[0] == 2);  // iid
    CHECK (static_cast<const juce::uint8*> (tracks[1].getData())[12] == 0); // muted track = disabled
    CHECK (static_cast<const juce::uint8*> (tracks[0].getData())[12] == 1);
}
