#include "engine/Engine.h"
#include "engine/TestToneInstrument.h"
#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

using namespace syntra;

namespace
{
EngineOptions offline() { return {false, 48000.0, 512}; }

float renderPeak (Engine& e, int samples)
{
    juce::AudioBuffer<float> out (2, samples);
    out.clear();
    e.renderOffline (out);
    return out.getMagnitude (0, samples);
}
} // namespace

TEST_CASE ("Engine plays a model channel and follows model changes", "[engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);

    Engine engine (project->getState(), project->getUndoManager(), offline());
    REQUIRE (engine.getChannelProcessor (ch.getId()) != nullptr);

    renderPeak (engine, 64); // picks up the snapshot
    engine.previewNote (ch.getId(), 69, 1.0f, true);
    CHECK (renderPeak (engine, 4096) > 0.05f);

    ch.setMuted (true, nullptr);
    engine.rebuildNow();
    renderPeak (engine, 512); // gain changes glide over one block
    CHECK (renderPeak (engine, 4096) == 0.0f);

    ch.setMuted (false, nullptr);
    project->setMasterVolume (0.0f, nullptr);
    engine.rebuildNow();
    renderPeak (engine, 512);
    CHECK (renderPeak (engine, 4096) == 0.0f);
}

TEST_CASE ("Engine creates and drops processors with the model", "[engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    Engine engine (project->getState(), project->getUndoManager(), offline());

    auto& um = project->getUndoManager();
    um.beginNewTransaction();
    auto ch = project->addChannel ("Tone", "builtin:testtone", &um);
    engine.rebuildNow();
    auto* proc = engine.getChannelProcessor (ch.getId());
    REQUIRE (proc != nullptr);
    CHECK (proc->getName() == "Test Tone");

    um.undo();
    engine.rebuildNow();
    CHECK (engine.getChannelProcessor (ch.getId()) == nullptr);
}

TEST_CASE ("Engine restores processor state from the model", "[engine]")
{
    registerCoreBuiltins();
    TestToneInstrument source;
    source.getParameterState().getParameter ("gain")->setValueNotifyingHost (0.25f);

    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    ch.setProcessorState (encodeProcessorState (source), nullptr);

    Engine engine (project->getState(), project->getUndoManager(), offline());
    auto* tone = dynamic_cast<TestToneInstrument*> (engine.getChannelProcessor (ch.getId()));
    REQUIRE (tone != nullptr);
    CHECK (std::abs (tone->getParameterState().getRawParameterValue ("gain")->load() - 0.25f) < 1e-4f);
}

TEST_CASE ("Fake engine behaves like an engine for the UI", "[engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    auto fake = createFakeEngine (project->getState());

    CHECK_FALSE (fake->getTransportState().playing);
    fake->play();
    CHECK (fake->getTransportState().playing);
    fake->stop();
    fake->setPositionTicks (960);
    CHECK (fake->getTransportState().tick == 960);
    CHECK (fake->getChannelProcessor (ch.getId()) != nullptr);
    CHECK (fake->getChannelProcessor ("nope") == nullptr);
}

namespace
{
/** Index of the first sample with |x| > threshold, or -1. */
int firstSound (const juce::AudioBuffer<float>& b, float threshold = 1e-4f)
{
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs (b.getSample (0, i)) > threshold)
            return i;
    return -1;
}
} // namespace

TEST_CASE ("Pattern mode plays notes at the right time", "[engine][sequencer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr); // 1920 ticks per second -> 1 tick = 25 samples at 48 kHz
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    project->getCurrentPattern().getNoteList (ch.getId(), true, nullptr).addNote (960, 480, 69, 1.0f, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.play();
    juce::AudioBuffer<float> out (2, 48000);
    engine.renderOffline (out);

    const int onset = firstSound (out);
    CHECK (onset >= 24000);
    CHECK (onset <= 24002);
    CHECK (engine.getTransportState().tick == 1920);
}

TEST_CASE ("Pattern mode loops the pattern", "[engine][sequencer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (1920, nullptr); // 1 s
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 240, 69, 1.0f, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.play();
    juce::AudioBuffer<float> out (2, 48000 * 3);
    // render in device-sized blocks to exercise wrapping inside a block
    juce::AudioBuffer<float> block (2, 441);
    for (int pos = 0; pos < out.getNumSamples(); pos += 441)
    {
        const int n = std::min (441, out.getNumSamples() - pos);
        juce::AudioBuffer<float> view (block.getArrayOfWritePointers(), 2, n);
        engine.renderOffline (view);
        out.copyFrom (0, pos, view, 0, 0, n);
    }

    // sound at the start of every second, silence in the middle of every second
    for (int sec = 0; sec < 3; ++sec)
    {
        CHECK (out.getMagnitude (0, sec * 48000, 3000) > 0.05f);
        CHECK (out.getMagnitude (0, sec * 48000 + 24000, 20000) == 0.0f);
    }
}

TEST_CASE ("Playback continues at the restart point after the end", "[engine][sequencer]")
{
    registerCoreBuiltins();
    std::unique_ptr<Project> project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (1920, nullptr);
    const Channel channel = project->addChannel ("Tone", "builtin:testtone", nullptr);
    pattern.getNoteList (channel.getId(), true, nullptr).addNote (0, 240, 69, 1.0f, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), offline());
    const auto tickAfter = [&engine] (int numSamples)
    {
        juce::AudioBuffer<float> audio (2, numSamples);
        engine.renderOffline (audio);
        return engine.getTransportState().tick;
    };

    SECTION ("of the pattern")
    {
        engine.setLoopRestart (960);
        engine.play();
        CHECK (tickAfter (12000) == 480);
        CHECK (tickAfter (48000) == 1440);
        juce::AudioBuffer<float> audio (2, 48000);
        engine.renderOffline (audio);
        CHECK (audio.getMagnitude (0, 0, 48000) == 0.0f);
        CHECK (engine.getTransportState().tick == 1440);
    }
    SECTION ("of a loop")
    {
        engine.setLoop (480, 1440);
        engine.setLoopRestart (960);
        engine.play();
        CHECK (tickAfter (24000 + 6000) == 1200);
    }
    SECTION ("unless the point is outside the loop")
    {
        engine.setLoop (480, 1440);
        engine.setLoopRestart (1680);
        engine.setPositionTicks (480);
        engine.play();
        CHECK (tickAfter (24000 + 6000) == 720);
    }
}

TEST_CASE ("Song mode plays the playlist", "[engine][sequencer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (1920, nullptr);
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 240, 69, 1.0f, nullptr);
    project->addClip ("pattern", pattern.getId(), 0, 1920, 1920, nullptr); // starts at 1 s

    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    juce::AudioBuffer<float> out (2, 72000);
    engine.renderOffline (out);
    const int onset = firstSound (out);
    CHECK (onset >= 48000);
    CHECK (onset <= 48002);
}

TEST_CASE ("Mixer routes channels through inserts", "[engine][mixer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    ch.setMixerInsert (1, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), offline());

    auto playAndMeasure = [&]
    {
        engine.rebuildNow();
        renderPeak (engine, 64);
        engine.previewNote (ch.getId(), 69, 1.0f, true);
        const float peak = renderPeak (engine, 4800);
        engine.previewNote (ch.getId(), 69, 0.0f, false);
        renderPeak (engine, 48000); // let the release finish
        return peak;
    };

    CHECK (playAndMeasure() > 0.05f);
    project->getInsert (1).setVolume (0.0f, nullptr);
    CHECK (playAndMeasure() == 0.0f);

    // insert 1 -> insert 2 -> master; muting insert 2 silences the channel
    project->getInsert (1).setVolume (0.8f, nullptr);
    project->getInsert (1).addRoute (2, 0.8f, false, nullptr);
    CHECK (playAndMeasure() > 0.05f);
    project->getInsert (2).setMuted (true, nullptr);
    CHECK (playAndMeasure() == 0.0f);

    // a routing cycle must not hang or crash; the cyclic edge is dropped
    project->getInsert (2).setMuted (false, nullptr);
    project->getInsert (2).addRoute (1, 0.8f, false, nullptr);
    CHECK (playAndMeasure() > 0.05f);
}

TEST_CASE ("Insert meters report the signal of each insert", "[engine][mixer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    ch.setMixerInsert (3, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), offline());
    renderPeak (engine, 64);
    engine.getInsertMeter (3);
    engine.previewNote (ch.getId(), 69, 1.0f, true);
    renderPeak (engine, 4800);
    CHECK (engine.getInsertMeter (3).peakL > 0.05f);
    CHECK (engine.getInsertMeter (4).peakL == 0.0f);
    CHECK (engine.getInsertMeter (0).peakL > 0.05f);
}

TEST_CASE ("File preview plays at the device rate and can be stopped", "[engine][preview]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    Engine engine (project->getState(), project->getUndoManager(), offline());
    renderPeak (engine, 64);

    // 0.5 s of 440 Hz at 44.1 kHz
    const auto file =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-preview-" + juce::Uuid().toString() + ".wav");
    {
        juce::AudioBuffer<float> tone (1, 22050);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 44100.0));
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        auto writer =
            wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }

    engine.previewFile (file);
    juce::AudioBuffer<float> out (2, 48000);
    out.clear();
    engine.renderOffline (out);
    CHECK (out.getMagnitude (0, 0, 20000) > 0.3f);
    CHECK (out.getMagnitude (1, 0, 20000) > 0.3f);      // mono file plays on both sides
    CHECK (out.getMagnitude (0, 24200, 23000) == 0.0f); // 0.5 s long at 48 kHz = 24000 samples
    CHECK_FALSE (engine.getRenderer().isPreviewPlaying());

    engine.previewFile (file);
    renderPeak (engine, 1000);
    engine.stopPreview();
    CHECK (renderPeak (engine, 4000) == 0.0f);

    engine.previewFile (juce::File ("/does/not/exist.wav")); // ignored
    CHECK (renderPeak (engine, 1000) == 0.0f);
    file.deleteFile();
}

TEST_CASE ("MIDI keyboard input plays the selected channel", "[engine][midi]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto a = project->addChannel ("A", "builtin:testtone", nullptr);
    auto b = project->addChannel ("B", "builtin:testtone", nullptr);
    b.setMixerInsert (2, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), offline());
    renderPeak (engine, 64);

    engine.receiveMidi (juce::MidiMessage::noteOn (1, 69, 1.0f)); // no selection -> first channel (A, master)
    renderPeak (engine, 2400);
    engine.getInsertMeter (2);
    CHECK (renderPeak (engine, 2400) > 0.05f);
    CHECK (engine.getInsertMeter (2).peakL == 0.0f);
    engine.receiveMidi (juce::MidiMessage::noteOff (1, 69));
    renderPeak (engine, 48000);

    project->setSelectedChannel (b.getId());
    engine.rebuildNow();
    engine.receiveMidi (juce::MidiMessage::noteOn (1, 69, 1.0f));
    renderPeak (engine, 2400);
    CHECK (engine.getInsertMeter (2).peakL > 0.05f); // channel B (insert 2) plays now

    engine.receiveMidi (juce::MidiMessage (0xf8)); // MIDI clock is ignored
    juce::ignoreUnused (a);
}

namespace
{
struct RecordingFixture
{
    std::unique_ptr<Project> project = []
    {
        registerCoreBuiltins();
        auto p = Project::createDefault();
        p->setBpm (120.0, nullptr);                            // 1920 ticks per second, 40 samples per tick at 48 kHz... (25 samples/tick)
        p->getCurrentPattern().setLengthTicks (1920, nullptr); // 1 s loop
        return p;
    }();
    Channel channel = project->addChannel ("Keys", "builtin:testtone", nullptr);
    Engine engine{project->getState(), project->getUndoManager(), offline()};

    void render (double seconds)
    {
        juce::AudioBuffer<float> out (2, (int) (seconds * 48000.0));
        engine.renderOffline (out);
    }

    std::vector<Note> notes() { return project->getCurrentPattern().getNoteList (channel.getId(), true, nullptr).getNotes(); }
};
} // namespace

TEST_CASE ("Recording turns keyboard notes into pattern notes", "[engine][midi][record]")
{
    RecordingFixture f;
    f.render (0.01);
    f.engine.setRecordArmed (true);
    f.engine.play();
    f.render (0.25);
    f.engine.receiveMidi (juce::MidiMessage::noteOn (1, 60, 0.5f));
    f.render (0.25);
    f.engine.receiveMidi (juce::MidiMessage::noteOff (1, 60));
    f.render (0.01);
    f.engine.consumeRecordedNotes();

    auto notes = f.notes();
    REQUIRE (notes.size() == 1);
    CHECK (std::abs (notes[0].getStart() - 480) <= 30);
    CHECK (std::abs (notes[0].getLength() - 480) <= 30);
    CHECK (notes[0].getKey() == 60);
    CHECK (std::abs (notes[0].getVelocity() - 0.5f) < 0.02f);

    // a note held across the loop end keeps its real length
    f.render (0.39); // now at ~0.9 s
    f.engine.receiveMidi (juce::MidiMessage::noteOn (1, 64, 1.0f));
    f.render (0.2); // wraps to ~0.1 s
    f.engine.receiveMidi (juce::MidiMessage::noteOff (1, 64));
    f.render (0.01);
    f.engine.consumeRecordedNotes();
    notes = f.notes();
    REQUIRE (notes.size() == 2);
    CHECK (std::abs (notes[1].getStart() - 1728) <= 40);
    CHECK (std::abs (notes[1].getLength() - 384) <= 40);

    // stopping ends the take: both notes are one undo step
    f.engine.stop();
    f.render (0.01);
    f.engine.consumeRecordedNotes();
    CHECK (f.project->getUndoManager().getUndoDescription() == "Record");
    f.project->getUndoManager().undo();
    CHECK (f.notes().empty());
}

TEST_CASE ("Recording quantize and replace mode", "[engine][midi][record]")
{
    RecordingFixture f;
    f.project->getCurrentPattern().getNoteList (f.channel.getId(), true, nullptr).addNote (0, 100, 40, 1.0f, nullptr);
    f.project->setRecordQuantize (240);
    f.project->setRecordReplaceMode (true);
    f.engine.rebuildNow();
    f.render (0.01);
    f.engine.setRecordArmed (true);
    f.engine.play();
    f.render (0.26); // ~499 ticks -> quantized to 480
    f.engine.receiveMidi (juce::MidiMessage::noteOn (1, 62, 1.0f));
    f.render (0.1);
    f.engine.receiveMidi (juce::MidiMessage::noteOff (1, 62));
    f.render (0.01);
    f.engine.consumeRecordedNotes();

    auto notes = f.notes();
    REQUIRE (notes.size() == 1); // the old note was replaced
    CHECK (notes[0].getStart() == 480);
    CHECK (notes[0].getKey() == 62);
}

TEST_CASE ("The playhead replaces old notes as it passes them", "[engine][midi][record]")
{
    RecordingFixture f;
    NoteList list = f.project->getCurrentPattern().getNoteList (f.channel.getId(), true, nullptr);
    list.addNote (0, 240, 40, 1.0f, nullptr);
    list.addNote (480, 960, 41, 1.0f, nullptr);
    list.addNote (1600, 240, 42, 1.0f, nullptr);
    f.project->setRecordReplaceMode (true);
    f.engine.rebuildNow();
    f.render (0.01);
    f.engine.setRecordArmed (true);

    SECTION ("and leaves the ones it did not reach")
    {
        f.engine.play();
        juce::AudioBuffer<float> audio (2, 24000);
        f.engine.renderOffline (audio);
        f.engine.consumeRecordedNotes();
        CHECK (audio.getMagnitude (0, 0, 24000) == 0.0f);
        std::vector<Note> notes = f.notes();
        REQUIRE (notes.size() == 2);
        CHECK (std::abs (notes[0].getStart() - 960) <= 2);
        CHECK (notes[0].getStart() + notes[0].getLength() == 1440);
        CHECK (notes[1].getStart() == 1600);
        CHECK (notes[1].getLength() == 240);

        f.engine.receiveMidi (juce::MidiMessage::noteOn (1, 62, 1.0f));
        f.render (0.1);
        f.engine.receiveMidi (juce::MidiMessage::noteOff (1, 62));
        f.render (0.2);
        f.engine.consumeRecordedNotes();
        f.engine.stop();
        f.render (0.01);
        f.engine.consumeRecordedNotes();
        notes = f.notes();
        REQUIRE (notes.size() == 2);
        CHECK (notes[0].getKey() == 42);
        CHECK (notes[1].getKey() == 62);
        CHECK (f.project->getUndoManager().undo());
        notes = f.notes();
        REQUIRE (notes.size() == 3);
        CHECK (notes[0].getStart() == 0);
        CHECK (notes[1].getStart() == 480);
        CHECK (notes[1].getLength() == 960);
    }
    SECTION ("only inside the loop, where recording stops at the end")
    {
        f.engine.setLoop (960, 1440);
        f.engine.setPositionTicks (960);
        for (int take = 0; take < 2; ++take)
        {
            f.engine.play();
            f.engine.consumeRecordedNotes();
            f.render (0.15);
            f.engine.receiveMidi (juce::MidiMessage::noteOn (1, 62 + take, 1.0f));
            f.render (0.2);
            f.engine.consumeRecordedNotes();
            const TransportState transport = f.engine.getTransportState();
            CHECK_FALSE (transport.playing);
            CHECK (transport.recordingEnd == 1440);
            CHECK (transport.tick == 960);

            const std::vector<Note> notes = f.notes();
            REQUIRE (notes.size() == 4);
            CHECK (notes[0].getLength() == 240);
            CHECK (notes[1].getStart() == 480);
            CHECK (notes[1].getLength() == 480);
            CHECK (notes[2].getStart() == 1600);
            CHECK (notes[3].getKey() == 62 + take);
            CHECK (std::abs (notes[3].getStart() - 1248) <= 20);
            CHECK (notes[3].getStart() + notes[3].getLength() == 1440);
            f.engine.receiveMidi (juce::MidiMessage::noteOff (1, 62 + take));
            f.render (0.01);
        }
        f.engine.setRecordArmed (false);
        f.engine.play();
        f.render (0.4);
        CHECK (f.engine.getTransportState().playing);
    }
    SECTION ("but not if new notes are added to the old ones")
    {
        f.project->setRecordReplaceMode (false);
        f.engine.rebuildNow();
        f.engine.play();
        f.render (0.5);
        f.engine.consumeRecordedNotes();
        CHECK (f.notes().size() == 3);
        CHECK (f.notes()[1].getStart() == 480);
    }
}

TEST_CASE ("Nothing is recorded unless armed and playing", "[engine][midi][record]")
{
    RecordingFixture f;
    f.render (0.01);
    f.engine.play();
    f.engine.receiveMidi (juce::MidiMessage::noteOn (1, 60, 1.0f));
    f.render (0.1);
    f.engine.receiveMidi (juce::MidiMessage::noteOff (1, 60));
    f.render (0.01);
    f.engine.consumeRecordedNotes();
    CHECK (f.notes().empty());
}

TEST_CASE ("Metronome clicks on every beat while playing", "[engine][metronome]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr); // a beat every 0.5 s
    Engine engine (project->getState(), project->getUndoManager(), offline());
    renderPeak (engine, 64);
    engine.setMetronome (true);
    engine.play();
    juce::AudioBuffer<float> out (2, 48000);
    out.clear();
    engine.renderOffline (out);
    CHECK (out.getMagnitude (0, 0, 1000) > 0.1f);      // beat 1 (accent)
    CHECK (out.getMagnitude (0, 2000, 20000) == 0.0f); // silence between clicks
    CHECK (out.getMagnitude (0, 24000, 1000) > 0.1f);  // beat 2

    engine.setMetronome (false);
    out.clear();
    engine.renderOffline (out);
    CHECK (out.getMagnitude (0, 2000, 46000) == 0.0f); // (a click that started at the block boundary may ring for 30 ms)
}

TEST_CASE ("Mixer changes during playback keep notes sounding (issue #12)", "[engine][sequencer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto ch = project->addChannel ("Pad", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (3840, nullptr); // 2 s
    auto list = pattern.getNoteList (ch.getId(), true, nullptr);
    list.addNote (0, 3800, 57, 1.0f, nullptr); // almost the whole pattern

    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.play();
    renderPeak (engine, 24000); // 0.5 s in, note sounding

    project->getInsert (5).setVolume (0.3f, nullptr); // unrelated fader
    engine.rebuildNow();
    CHECK (renderPeak (engine, 4800) > 0.05f);
    ch.setVolume (0.7f, nullptr); // the channel's own volume
    engine.rebuildNow();
    CHECK (renderPeak (engine, 4800) > 0.05f);

    // editing the sounding note away releases it (release 150 ms, so silent after ~0.2 s)
    list.clear (nullptr);
    engine.rebuildNow();
    renderPeak (engine, 12000);
    CHECK (renderPeak (engine, 4800) == 0.0f);
}

TEST_CASE ("Pattern clips longer than the pattern repeat it (issue #10)", "[sequence]")
{
    auto p = Project::createDefault();
    auto ch = p->addChannel ("Hat", "builtin:testtone", nullptr);
    auto pattern = p->getCurrentPattern();
    pattern.setLengthTicks (960, nullptr); // one beat
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 240, 42, 1.0f, nullptr);
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (480, 240, 44, 1.0f, nullptr);
    auto clip = p->addClip ("pattern", pattern.getId(), 0, 0, 2400, nullptr); // 2.5 beats
    clip.setOffset (480, nullptr);                                            // starts in the middle of the pattern

    auto seq = compileSong (*p, {{ch.getId(), {0, 0}}}, 0.0f);
    std::vector<std::pair<juce::int64, int>> ons;
    for (auto& e : seq.events)
        if (e.isNoteOn())
            ons.push_back ({e.tick, e.key});
    // pattern positions 480 (44), then repeats: 0 (42), 480 (44), 0 (42), 480 (44); the clip ends at 2400
    REQUIRE (ons.size() == 5);
    CHECK (ons[0] == std::make_pair ((juce::int64) 0, 44));
    CHECK (ons[1] == std::make_pair ((juce::int64) 480, 42));
    CHECK (ons[2] == std::make_pair ((juce::int64) 960, 44));
    CHECK (ons[3] == std::make_pair ((juce::int64) 1440, 42));
    CHECK (ons[4] == std::make_pair ((juce::int64) 1920, 44));
}

TEST_CASE ("Undoing a processorState change restores the live processor (issue #7)", "[engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    Engine engine (project->getState(), project->getUndoManager(), offline());
    auto* tone = dynamic_cast<TestToneInstrument*> (engine.getChannelProcessor (ch.getId()));
    REQUIRE (tone != nullptr);
    auto gain = [tone] { return tone->getParameterState().getRawParameterValue ("gain")->load(); };
    const float original = gain();

    // the UI changes the sound: sets the live processor and the model (one undo step)
    TestToneInstrument other;
    other.getParameterState().getParameter ("gain")->setValueNotifyingHost (0.9f);
    auto& um = project->getUndoManager();
    um.beginNewTransaction ("Load sound");
    ch.setProcessorState (encodeProcessorState (other), &um);
    engine.rebuildNow();
    CHECK (std::abs (gain() - 0.9f) < 1e-3f);

    um.undo();
    engine.rebuildNow();
    CHECK (std::abs (gain() - original) < 1e-3f);
    CHECK (engine.getChannelProcessor (ch.getId()) == tone); // same processor, restored in place
}

TEST_CASE ("Automation lanes follow points inside their clips", "[automation]")
{
    auto project = Project::createDefault();
    auto a = project->addAutomation ("master/volume", "Fade", nullptr);
    a.addPoint (0, 0.0f, nullptr);
    a.addPoint (1920, 1.0f, nullptr);
    project->addClip ("automation", a.getId(), 3, 3840, 1920, nullptr);
    project->addClip ("automation", a.getId(), 3, 7680, 960, nullptr); // only the first half of the curve

    auto lane = compileAutomation (a, project->getClips());
    float v = -1.0f;
    CHECK_FALSE (lane.valueAt (1000.0, v)); // before the first clip: not active
    REQUIRE (lane.valueAt (3840.0, v));
    CHECK (v == 0.0f);
    lane.valueAt (4800.0, v);
    CHECK (std::abs (v - 0.5f) < 1e-3f);
    lane.valueAt (6000.0, v); // between clips: holds the last value
    CHECK (std::abs (v - 1.0f) < 1e-3f);
    lane.valueAt (7680.0 + 480.0, v);
    CHECK (std::abs (v - 0.25f) < 1e-3f);
    lane.valueAt (20000.0, v);
    CHECK (std::abs (v - 0.5f) < 1e-3f);

    a.getPoints()[0].setShape ("hold", nullptr);
    lane = compileAutomation (a, project->getClips());
    lane.valueAt (4800.0, v);
    CHECK (v == 0.0f); // hold: stays at the first point's value until the next point
}

TEST_CASE ("Automation drives channel volume, effect parameters and tempo", "[automation][engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto ch = project->addChannel ("Pad", "builtin:testtone", nullptr);
    ch.setMixerInsert (1, nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (7680, nullptr); // 4 s
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 7600, 69, 1.0f, nullptr);
    project->addClip ("pattern", pattern.getId(), 0, 0, 7680, nullptr);

    // channel volume: silent for 1 s, then a jump to 0 dB
    auto vol = project->addAutomation ("channel:" + ch.getId() + "/volume", "Volume", nullptr);
    vol.addPoint (0, 0.0f, nullptr).setShape ("hold", nullptr);
    vol.addPoint (1920, 0.8f, nullptr);
    project->addClip ("automation", vol.getId(), 1, 0, 7680, nullptr);

    // effect parameter: EQ output -24 dB from 2 s on
    project->getInsert (1).setSlotProcessor (0, "builtin:eq", nullptr);
    auto eqOut = project->addAutomation ("insert:1/slot:0/param:output", "EQ out", nullptr);
    eqOut.addPoint (0, 0.5f, nullptr).setShape ("hold", nullptr);    // 0 dB (range -24..24)
    eqOut.addPoint (3840, 0.0f, nullptr).setShape ("hold", nullptr); // -24 dB
    project->addClip ("automation", eqOut.getId(), 2, 0, 7680, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    juce::AudioBuffer<float> out (2, 48000 * 3);
    out.clear();
    engine.renderOffline (out);

    auto db = [&] (double fromSec, double toSec)
    { return juce::Decibels::gainToDecibels (out.getRMSLevel (0, (int) (fromSec * 48000), (int) ((toSec - fromSec) * 48000)), -120.0f); };
    CHECK (db (0.1, 0.9) < -80.0f); // volume automated to 0
    const float loud = db (1.2, 1.9);
    CHECK (loud > -30.0f);                                    // after the jump
    CHECK (std::abs ((loud - db (2.2, 2.9)) - 24.0f) < 1.0f); // EQ output -24 dB from 2 s

    // tempo automation: 60 BPM constant -> the transport moves 960 ticks per second
    auto tempo = project->addAutomation ("tempo", "Tempo", nullptr);
    tempo.addPoint (0, (float) ((60.0 - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)), nullptr).setShape ("hold", nullptr);
    project->addClip ("automation", tempo.getId(), 4, 0, 7680, nullptr);
    engine.rebuildNow();
    engine.setPositionTicks (0);
    juce::AudioBuffer<float> second (2, 48000);
    engine.renderOffline (second);
    CHECK (std::abs (engine.getTransportState().tick - 960) <= 2);
    CHECK (std::abs (engine.getTransportState().bpm - 60.0) < 0.01);
}

TEST_CASE ("Live note-off goes to the note's channel after the selection changed (issue #14)", "[engine][midi]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto a = project->addChannel ("A", "builtin:testtone", nullptr);
    a.setMixerInsert (1, nullptr);
    auto b = project->addChannel ("B", "builtin:testtone", nullptr);
    b.setMixerInsert (2, nullptr);
    project->setSelectedChannel (a.getId());
    Engine engine (project->getState(), project->getUndoManager(), offline());
    renderPeak (engine, 64);

    engine.receiveMidi (juce::MidiMessage::noteOn (1, 69, 1.0f)); // plays on A
    renderPeak (engine, 2400);
    project->setSelectedChannel (b.getId()); // user clicks B while holding the key
    engine.rebuildNow();
    renderPeak (engine, 512);
    engine.receiveMidi (juce::MidiMessage::noteOff (1, 69)); // must release A
    renderPeak (engine, 24000);                              // release 150 ms
    engine.getInsertMeter (1);
    renderPeak (engine, 2400);
    CHECK (engine.getInsertMeter (1).peakL == 0.0f); // A is silent: no hanging note
    CHECK (engine.getInsertMeter (2).peakL == 0.0f); // B never played
}

TEST_CASE ("Changing the length of a sounding note moves its end instead of cutting it", "[engine][sequencer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (1920 * 8, nullptr);
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 1920 * 4, 69, 1.0f, nullptr);
    auto clip = project->addClip ("pattern", pattern.getId(), 0, 0, 1920 * 8, nullptr);

    project->addClip ("pattern", project->addPattern ("Empty", nullptr).getId(), 1, 0, 1920 * 8, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    auto renderSecond = [&]
    {
        juce::AudioBuffer<float> second (2, 48000);
        engine.renderOffline (second);
        return second;
    };
    CHECK (renderSecond().getMagnitude (0, 24000, 24000) > 0.05f);

    SECTION ("shorter, but still ahead of the playhead")
    {
        clip.setLength (1920 * 2, nullptr);
        engine.rebuildNow();
        CHECK (renderSecond().getMagnitude (0, 24000, 20000) > 0.05f);
        CHECK (renderSecond().getMagnitude (0, 24000, 24000) == 0.0f);
    }
    SECTION ("shorter than what has been played")
    {
        clip.setLength (960, nullptr);
        engine.rebuildNow();
        CHECK (renderSecond().getMagnitude (0, 24000, 24000) == 0.0f);
    }
    SECTION ("several changes in a row")
    {
        for (const juce::int64 length : {1920 * 5, 1920 * 3, 1920 * 2})
        {
            clip.setLength (length, nullptr);
            engine.rebuildNow();
            juce::AudioBuffer<float> block (2, 4800);
            engine.renderOffline (block);
            CHECK (block.getMagnitude (0, 2400, 2400) > 0.05f);
        }
        renderSecond();
        CHECK (renderSecond().getMagnitude (0, 24000, 24000) == 0.0f);
    }
}

TEST_CASE ("Moving a sounding note keeps it playing", "[engine][sequencer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (1920 * 4, nullptr);
    auto list = pattern.getNoteList (ch.getId(), true, nullptr);
    list.addNote (0, 1920 * 2, 69, 1.0f, nullptr);
    auto note = list.getNotes().front();

    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.play();
    auto crossings = [&] (int numSamples)
    {
        juce::AudioBuffer<float> block (2, numSamples);
        engine.renderOffline (block);
        int count = 0;
        for (int i = numSamples / 2 + 1; i < numSamples; ++i)
            count += block.getSample (0, i - 1) < 0.0f && block.getSample (0, i) >= 0.0f ? 1 : 0;
        return count;
    };
    CHECK (std::abs (crossings (19200) - 88) <= 2);

    SECTION ("to another key, with the end of a preview on that key")
    {
        engine.previewNote (ch.getId(), 81, 0.8f, true);
        note.setKey (81, nullptr);
        engine.rebuildNow();
        crossings (4800);
        engine.previewNote (ch.getId(), 81, 0.0f, false);
        CHECK (crossings (19200) > 150);
        crossings (48000);
        crossings (9600);
        CHECK (crossings (9600) == 0);
    }
    SECTION ("in time, still under the playhead")
    {
        note.setStart (240, nullptr);
        engine.rebuildNow();
        CHECK (std::abs (crossings (19200) - 88) <= 2);
    }
    SECTION ("away from the playhead")
    {
        note.setStart (1920 * 2, nullptr);
        engine.rebuildNow();
        crossings (9600);
        CHECK (crossings (9600) == 0);
    }
    SECTION ("a new note elsewhere does not replace a deleted one")
    {
        list.getTree().removeChild (note.getTree(), nullptr);
        list.addNote (1920 * 3, 240, 72, 1.0f, nullptr);
        engine.rebuildNow();
        crossings (9600);
        CHECK (crossings (9600) == 0);
    }
}

TEST_CASE ("MIDI learn maps a controller, which then moves its target", "[engine][midi][learn]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    ch.setMixerInsert (1, nullptr);
    project->getInsert (1).setSlotProcessor (0, "builtin:eq", nullptr);
    Engine engine (project->getState(), project->getUndoManager(), offline());

    // learn: the next controller creates the mapping (one undo step), its value is not applied
    engine.startMidiLearn ("channel:" + ch.getId() + "/volume");
    CHECK (engine.isLearningMidi());
    engine.receiveMidi (juce::MidiMessage::controllerEvent (3, 21, 5), "Knobs");
    engine.consumeControllers();
    CHECK_FALSE (engine.isLearningMidi());
    auto mappings = project->getControllerMappings();
    REQUIRE (mappings.size() == 1);
    CHECK (mappings[0].getDeviceName() == "Knobs");
    CHECK (mappings[0].getMidiChannel() == 3);
    CHECK (mappings[0].getCc() == 21);
    CHECK (project->findChannel (ch.getId()).getVolume() == 0.8f);

    // the mapped controller moves the fader; the last value of a burst wins
    engine.receiveMidi (juce::MidiMessage::controllerEvent (3, 21, 0), "Knobs");
    engine.receiveMidi (juce::MidiMessage::controllerEvent (3, 21, 127), "Knobs");
    engine.consumeControllers();
    CHECK (project->findChannel (ch.getId()).getVolume() == 1.0f);
    // other device or channel: not mapped
    engine.receiveMidi (juce::MidiMessage::controllerEvent (3, 21, 0), "Other");
    engine.receiveMidi (juce::MidiMessage::controllerEvent (4, 21, 0), "Knobs");
    engine.consumeControllers();
    CHECK (project->findChannel (ch.getId()).getVolume() == 1.0f);

    // effect parameter with a range: controller 0..127 -> 0.25..0.75 of the parameter
    auto eq = project->addControllerMapping ({}, 0, 74, "insert:1/slot:0/param:output", nullptr);
    eq.setRange (0.25f, 0.75f, nullptr);
    engine.rebuildNow();
    engine.receiveMidi (juce::MidiMessage::controllerEvent (1, 74, 127), "Anything");
    engine.consumeControllers();
    auto* proc = engine.getSlotProcessor (1, 0);
    REQUIRE (proc != nullptr);
    juce::RangedAudioParameter* output = nullptr;
    for (auto* p : proc->getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->getParameterID() == "output")
            output = r;
    REQUIRE (output != nullptr);
    CHECK (std::abs (output->getValue() - 0.75f) < 1.0e-3f);

    // cancelling learn creates nothing
    engine.startMidiLearn ("master/volume");
    engine.startMidiLearn ({});
    engine.receiveMidi (juce::MidiMessage::controllerEvent (1, 1, 64), "Knobs");
    engine.consumeControllers();
    CHECK (project->getControllerMappings().size() == 2);

    // undo removes the learned mapping
    project->getUndoManager().undo();
    CHECK (project->getControllerMappings().size() == 1);
}

TEST_CASE ("Clip edges inside a bent automation curve play the drawn curve (issue #53)", "[automation]")
{
    auto project = Project::createDefault();
    auto automation = project->addAutomation ("master/volume", "Volume", nullptr);
    automation.addPoint (0, 0.1f, nullptr).setTension (0.6f, nullptr);
    automation.addPoint (1920, 0.9f, nullptr);

    // the uncut curve: one clip over all of it
    auto full = project->addClip ("automation", automation.getId(), 0, 0, 1920, nullptr);
    const auto reference = compileAutomation (automation, project->getClips());

    for (auto [offset, length] : {std::pair<juce::int64, juce::int64>{480, 1440}, {0, 1000}, {300, 900}})
    {
        INFO ("offset " << offset << ", length " << length);
        full.setOffset (offset, nullptr);
        full.setLength (length, nullptr);
        full.setStart (5000, nullptr); // anywhere on the timeline
        const auto cut = compileAutomation (automation, project->getClips());
        for (juce::int64 t = 0; t < length; t += 37)
        {
            float expected = 0.0f, actual = 0.0f;
            REQUIRE (reference.valueAt ((double) (offset + t), expected));
            REQUIRE (cut.valueAt ((double) (5000 + t), actual));
            CHECK (std::abs (actual - expected) < 1.0e-5f);
        }
        // after the clip the value holds where the clip ended
        float end = 0.0f, after = 0.0f;
        REQUIRE (reference.valueAt ((double) (offset + length), end));
        REQUIRE (cut.valueAt ((double) (5000 + length + 100), after));
        CHECK (std::abs (after - end) < 1.0e-5f);
    }
}

TEST_CASE ("Level changes rebuild once and do not recompile the song (issue #65)", "[engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 480, 69, 1.0f, nullptr);
    project->addClip ("pattern", pattern.getId(), 0, 0, 3840, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), offline());
    const int start = engine.getSequenceCompileCount();
    CHECK (start == 1); // the first snapshot, built once

    for (float v : {0.1f, 0.5f, 0.7f})
    {
        ch.setVolume (v, nullptr);
        project->getInsert (0).setPan (v - 0.5f, nullptr);
        project->setMasterVolume (v, nullptr);
        engine.rebuildNow();
    }
    CHECK (engine.getSequenceCompileCount() == start);

    // a note edit compiles again, and the song plays the new note
    pattern.getNoteList (ch.getId(), true, nullptr).addNote (960, 480, 72, 1.0f, nullptr);
    engine.rebuildNow();
    CHECK (engine.getSequenceCompileCount() == start + 1);
    ch.setVolume (0.8f, nullptr);
    project->setMasterVolume (0.8f, nullptr);
    engine.rebuildNow();
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    juce::AudioBuffer<float> out (2, 48000);
    out.clear();
    engine.renderOffline (out);
    CHECK (out.getMagnitude (0, 24000, 4000) > 0.05f); // the second note (beat 2 at 130 BPM ~ 0.46 s) sounds
}

TEST_CASE ("Solo follows the routing (issue #56)", "[engine][mixer]")
{
    // positions: 0 master, 1 drums -> 2 bus and -> master, 2 bus -> master, 3 keys -> master, 4 sidechain source of 1
    RenderSnapshot snap;
    snap.inserts.resize (5);
    snap.inserts[1].sends = {{2, 1.0f}, {0, 0.5f}};
    snap.inserts[2].sends = {{0, 1.0f}};
    snap.inserts[3].sends = {{0, 1.0f}};
    snap.inserts[4].sends = {{0, 1.0f}};
    snap.inserts[1].sidechainSources = {{4, 1.0f}};

    SECTION ("soloing an insert keeps the bus it plays through")
    {
        applySolo (snap, {1});
        CHECK_FALSE (snap.inserts[1].muted);
        CHECK_FALSE (snap.inserts[2].muted);
        CHECK (snap.inserts[1].sends.size() == 2);
        CHECK (snap.inserts[3].muted);
        CHECK_FALSE (snap.inserts[4].muted);   // still feeds the sidechain ...
        CHECK (snap.inserts[4].sends.empty()); // ... but is not heard
    }
    SECTION ("soloing a bus keeps its sources, only through the bus")
    {
        applySolo (snap, {2});
        CHECK_FALSE (snap.inserts[2].muted);
        CHECK_FALSE (snap.inserts[1].muted);
        REQUIRE (snap.inserts[1].sends.size() == 1);
        CHECK (snap.inserts[1].sends[0].first == 2); // the direct route to the master is dropped
        CHECK (snap.inserts[3].muted);
        CHECK (snap.inserts[4].muted); // insert 1 is not audible on its own, so its sidechain source is not needed
    }
}

TEST_CASE ("Soloed inserts are heard through their bus, send levels glide, monitoring can be switched off", "[engine][mixer]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    ch.setMixerInsert (1, nullptr);
    project->getInsert (1).addRoute (2, 0.8f, false, nullptr); // insert 1 -> bus 2 -> master
    Engine engine (project->getState(), project->getUndoManager(), offline());

    auto masterPeak = [&]
    {
        engine.rebuildNow();
        renderPeak (engine, 64); // gain changes ramp within the first block
        engine.previewNote (ch.getId(), 69, 1.0f, true);
        const float peak = renderPeak (engine, 4800);
        engine.previewNote (ch.getId(), 69, 0.0f, false);
        renderPeak (engine, 48000);
        return peak;
    };
    project->getInsert (1).setSolo (true, nullptr);
    CHECK (masterPeak() > 0.05f); // before #56 the bus was muted and this was silent
    project->getInsert (1).setSolo (false, nullptr);
    project->getInsert (3).setSolo (true, nullptr);
    CHECK (masterPeak() == 0.0f);
    project->getInsert (3).setSolo (false, nullptr);

    // a send level change ramps instead of jumping: with a constant input the output changes smoothly
    engine.rebuildNow();
    engine.previewNote (ch.getId(), 69, 1.0f, true);
    renderPeak (engine, 4800);
    project->getInsert (1).getRoutes()[0].setLevel (0.0f, nullptr);
    engine.rebuildNow();
    juce::AudioBuffer<float> out (2, 512);
    out.clear();
    engine.renderOffline (out);
    // the first samples still carry the old level, the end is (almost) silent
    CHECK (out.getMagnitude (0, 0, 64) > 0.02f);
    CHECK (out.getMagnitude (0, 448, 64) < out.getMagnitude (0, 0, 64) * 0.2f);
    engine.previewNote (ch.getId(), 69, 0.0f, false);

    // input monitoring: an armed insert plays its input unless switched off
    project->getInsert (1).getRoutes()[0].setLevel (0.8f, nullptr);
    project->getInsert (4).setArmed (true, nullptr);
    juce::AudioBuffer<float> input (2, 4800);
    for (int i = 0; i < 4800; ++i)
        input.setSample (0, i, 0.5f * std::sin ((float) i * 0.05f)), input.setSample (1, i, input.getSample (0, i));
    auto inputPeak = [&]
    {
        engine.rebuildNow();
        juce::AudioBuffer<float> o (2, 4800);
        juce::AudioBuffer<float> settle (2, 64), settleInput (2, 64);
        settleInput.clear();
        engine.renderOffline (settle, settleInput); // gain ramps of the new snapshot
        o.clear();
        engine.renderOffline (o, input);
        renderPeak (engine, 48000);
        return o.getMagnitude (0, 0, 4800);
    };
    CHECK (inputPeak() > 0.1f);
    project->getInsert (4).setMonitoringInput (false, nullptr);
    CHECK (inputPeak() == 0.0f);
}

TEST_CASE ("Metronome and play head follow time signature changes in the song", "[engine][metronome]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);         // a beat (quarter) every 0.5 s = 24000 samples
    project->setTimeSigAt (1, 3, 4, nullptr); // bar 2 on: 3/4
    project->addClip ("pattern", project->getCurrentPattern().getId(), 0, 0, 6 * 3840, nullptr); // a song longer than the render
    Engine engine (project->getState(), project->getUndoManager(), offline());
    engine.setPlayMode (PlayMode::Song);
    renderPeak (engine, 64);
    engine.setPositionTicks (0);
    engine.setMetronome (true);
    engine.play();
    juce::AudioBuffer<float> out (2, 24000 * 12);
    out.clear();
    engine.renderOffline (out);

    // accented clicks are 1500 Hz, others 1000 Hz: count zero crossings in the first 20 ms of a click
    auto isAccent = [&] (int start)
    {
        int crossings = 0;
        for (int i = start + 1; i < start + 960; ++i)
            crossings += (out.getSample (0, i - 1) < 0.0f) != (out.getSample (0, i) < 0.0f) ? 1 : 0;
        return crossings > 50; // 1500 Hz: ~60, 1000 Hz: ~40
    };
    CHECK (out.getMagnitude (0, 24000, 600) > 0.1f); // a click on beat 2
    CHECK (isAccent (0));
    CHECK_FALSE (isAccent (24000));
    CHECK_FALSE (isAccent (72000));
    CHECK (isAccent (96000)); // bar 2 (after four quarters)
    CHECK_FALSE (isAccent (144000));
    CHECK (isAccent (168000)); // bar 3: three quarters after bar 2
    CHECK (isAccent (240000)); // bar 4

    auto info = engine.getRenderer().getPlayHead().getPosition();
    REQUIRE (info.hasValue());
    REQUIRE (info->getTimeSignature().hasValue());
    CHECK (info->getTimeSignature()->numerator == 3);
}
