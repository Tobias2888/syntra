#include "engine/Engine.h"
#include "engine/Renderer.h"
#include "engine/TestToneInstrument.h"
#include "io/AppSettings.h"
#include "io/MidiFile.h"
#include "io/ProjectFile.h"
#include "io/Render.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

using namespace syntra;

namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-test-" + juce::Uuid().toString());
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

std::unique_ptr<Project> beatProject()
{
    registerCoreBuiltins();
    auto p = Project::createDefault();
    p->setBpm (120.0, nullptr);
    auto ch = p->addChannel ("Tone", "builtin:testtone", nullptr);
    auto pattern = p->getCurrentPattern();
    pattern.setLengthTicks (3840, nullptr); // 2 s at 120 BPM
    auto list = pattern.getNoteList (ch.getId(), true, nullptr);
    for (int i = 0; i < 4; ++i)
        list.addNote (i * 960, 240, 69, 1.0f, nullptr);
    return p;
}

class SlowInstrument final : public juce::AudioProcessor
{
public:
    SlowInstrument() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo())) {}

    const juce::String getName() const override { return "Slow"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        for (const juce::MidiMessageMetadata metadata : midi)
        {
            const juce::MidiMessage message = metadata.getMessage();
            if (message.isNoteOn())
            {
                playing = juce::Time::getMillisecondCounter() - created > kLoadingMs;
            }
            playing = playing && !message.isNoteOff() && !message.isAllSoundOff();
        }
        audio.clear();
        if (!playing)
            return;

        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        {
            juce::FloatVectorOperations::fill (audio.getWritePointer (channel), 0.5f, audio.getNumSamples());
        }
    }

private:
    static constexpr juce::uint32 kLoadingMs = 400;

    const juce::uint32 created = juce::Time::getMillisecondCounter();
    bool playing = false;
};
} // namespace

TEST_CASE (".snt save and load round trip", "[io]")
{
    TempDir tmp;
    auto p = beatProject();
    p->setName ("My Beat", nullptr);
    const auto file = tmp.dir.getChildFile ("beat.snt");
    REQUIRE (io::saveProject (*p, file).wasOk());
    REQUIRE (file.existsAsFile());

    juce::ZipFile zip (file);
    CHECK (zip.getEntry ("project.xml") != nullptr);

    juce::String error;
    auto loaded = io::loadProject (file, error);
    REQUIRE (loaded != nullptr);
    CHECK (loaded->getName() == "My Beat");
    CHECK (loaded->toXmlString() == p->toXmlString());

    // overwrite works and keeps a valid file
    p->setBpm (90.0, nullptr);
    REQUIRE (io::saveProject (*p, file).wasOk());
    CHECK (io::loadProject (file, error)->getBpm() == 90.0);
}

TEST_CASE ("Loading bad files reports errors", "[io]")
{
    TempDir tmp;
    juce::String error;
    CHECK (io::loadProject (tmp.dir.getChildFile ("missing.snt"), error) == nullptr);
    CHECK (error.contains ("not found"));

    const auto garbage = tmp.dir.getChildFile ("garbage.snt");
    garbage.replaceWithText ("hello");
    error = {};
    CHECK (io::loadProject (garbage, error) == nullptr);
    CHECK (error.isNotEmpty());

    // plain XML is accepted
    const auto plain = tmp.dir.getChildFile ("plain.snt");
    plain.replaceWithText (Project::createDefault()->toXmlString());
    CHECK (io::loadProject (plain, error) != nullptr);
}

TEST_CASE ("Processor states are stored before saving", "[io]")
{
    TempDir tmp;
    auto p = beatProject();
    auto ch = p->getChannels().front();
    Engine engine (p->getState(), p->getUndoManager(), {false, 48000.0, 512});
    auto* tone = dynamic_cast<TestToneInstrument*> (engine.getChannelProcessor (ch.getId()));
    REQUIRE (tone != nullptr);
    tone->getParameterState().getParameter ("gain")->setValueNotifyingHost (0.123f);

    const auto file = tmp.dir.getChildFile ("states.snt");
    REQUIRE (io::saveProject (*p, file, &engine).wasOk());

    juce::String error;
    auto loaded = io::loadProject (file, error);
    REQUIRE (loaded != nullptr);
    TestToneInstrument restored;
    REQUIRE (restoreProcessorState (restored, loaded->findChannel (ch.getId()).getProcessorState()));
    CHECK (std::abs (restored.getParameterState().getRawParameterValue ("gain")->load() - 0.123f) < 1e-3f);
}

TEST_CASE ("Autosaver saves only after changes", "[io]")
{
    TempDir tmp;
    auto p = beatProject();
    p->setName ("Auto", nullptr);
    io::Autosaver autosaver (*p, nullptr, tmp.dir, 3600);
    CHECK (autosaver.saveIfNeeded() == juce::File());
    p->setBpm (100.0, nullptr);
    const auto saved = autosaver.saveIfNeeded();
    CHECK (saved.existsAsFile());
    CHECK (saved.getFileName() == "Auto-autosave.snt");
    CHECK (autosaver.saveIfNeeded() == juce::File());
}

TEST_CASE ("App settings: MCP token, port and recent files", "[io]")
{
    TempDir tmp;
    AppSettings settings (tmp.dir.getChildFile ("test.settings"));
    const auto token = settings.getMcpToken();
    CHECK (token.length() == 64);
    CHECK (token.containsOnly ("0123456789abcdef"));
    CHECK (settings.getMcpToken() == token);
    CHECK (settings.regenerateMcpToken() != token);
    CHECK (settings.getMcpPort() == AppSettings::kDefaultMcpPort);
    CHECK_FALSE (settings.isMcpEnabled());
    settings.setMcpPort (5);
    CHECK (settings.getMcpPort() == 1024);

    const auto a = tmp.dir.getChildFile ("a.snt"), b = tmp.dir.getChildFile ("b.snt");
    settings.addRecentProject (a);
    settings.addRecentProject (b);
    settings.addRecentProject (a);
    juce::StringArray expected;
    expected.add (a.getFullPathName());
    expected.add (b.getFullPathName());
    CHECK (settings.getRecentProjects() == expected);
}

TEST_CASE ("Rendering a pattern produces sound of the right length", "[io][render]")
{
    auto p = beatProject();
    io::RenderOptions options;
    options.mode = PlayMode::Pattern;
    options.patternLoops = 2;
    options.tailSeconds = 1.0;

    juce::AudioBuffer<float> out;
    REQUIRE (io::renderToBuffer (*p, options, out).wasOk());
    CHECK (out.getNumSamples() == 48000 * 5); // 2 loops x 2 s + 1 s tail
    auto stats = io::analyse (out, 48000.0);
    CHECK_FALSE (stats.silent);
    CHECK (stats.peak > 0.05f);
    CHECK (stats.peak < 1.0f);
    CHECK (stats.lufs > -60.0);
    // the last half second of the tail is silent (release 150 ms, no looping into the tail)
    CHECK (out.getMagnitude (0, 48000 * 5 - 24000, 24000) == 0.0f);
    CHECK (p->getUndoManager().getNumActionsInCurrentTransaction() == 0); // source project untouched
}

TEST_CASE ("Renders do not start the first note again at the end", "[io][render]")
{
    const double bpm = GENERATE (97.0, 120.0, 130.0, 133.7);
    const bool followsTempo = GENERATE (false, true);
    INFO (bpm << " " << followsTempo);
    const std::unique_ptr<Project> p = beatProject();
    p->setBpm (bpm, nullptr);
    p->addClip ("pattern", p->getCurrentPattern().getId(), 0, 0, 3840, nullptr);
    if (followsTempo)
    {
        Automation tempo = p->addAutomation ("tempo", "Tempo", nullptr);
        tempo.addPoint (0, static_cast<float> ((bpm - 20.0) / 280.0), nullptr);
        p->addClip ("automation", tempo.getId(), 1, 0, 3840, nullptr);
    }

    io::RenderOptions options;
    options.mode = followsTempo ? PlayMode::Song : PlayMode::Pattern;
    options.tailSeconds = 1.0;
    juce::AudioBuffer<float> out;
    REQUIRE (io::renderToBuffer (*p, options, out).wasOk());
    const int end = static_cast<int> (4.0 * 60.0 / bpm * 48000.0);
    CHECK (std::abs (out.getNumSamples() - (end + 48000)) < 100);
    CHECK (out.getMagnitude (0, 2000) > 0.01f);
    CHECK (out.getMagnitude (end - 200, out.getNumSamples() - end + 200) < 0.001f);
}

TEST_CASE ("Renders wait for instruments that load in the background", "[io][render]")
{
    registerBuiltin ({"slow-test", "Slow", "Test", ProcessorKind::Instrument, [] { return std::make_unique<SlowInstrument>(); }});
    const std::unique_ptr<Project> p = beatProject();
    p->getChannels().front().setProcessorType ("builtin:slow-test", nullptr);

    io::RenderOptions options;
    options.mode = PlayMode::Pattern;
    options.tailSeconds = 1.0;
    juce::AudioBuffer<float> out;
    REQUIRE (io::renderToBuffer (*p, options, out).wasOk());
    CHECK (out.getNumSamples() == 48000 * 3);
    CHECK (out.getMagnitude (0, 4800) > 0.1f);
    CHECK (out.getMagnitude (48000 * 2, 48000) == 0.0f);
}

TEST_CASE ("Processors know that a render is offline", "[io][render]")
{
    registerCoreBuiltins();
    const std::unique_ptr<Project> p = beatProject();
    const juce::String id = p->getChannels().front().getId();
    Engine live (p->getState(), p->getUndoManager(), {false, 48000.0, 512});
    Engine offline (p->getState(), p->getUndoManager(), {false, 48000.0, 512, true});
    CHECK_FALSE (live.getChannelProcessor (id)->isNonRealtime());
    CHECK (offline.getChannelProcessor (id)->isNonRealtime());
}

TEST_CASE ("Rendering the song and to a WAV file", "[io][render]")
{
    TempDir tmp;
    auto p = beatProject();
    p->addClip ("pattern", p->getCurrentPattern().getId(), 0, 3840, 3840, nullptr); // 2..4 s

    io::RenderOptions options;
    options.tailSeconds = 0.5;
    io::AudioStats stats;
    const auto wav = tmp.dir.getChildFile ("song.wav");
    REQUIRE (io::renderToWavFile (*p, options, wav, &stats).wasOk());
    CHECK (std::abs (stats.durationSeconds - 4.5) < 0.01);

    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (new juce::FileInputStream (wav), true));
    REQUIRE (reader != nullptr);
    CHECK (reader->numChannels == 2);
    CHECK (reader->bitsPerSample == 24);
    CHECK (reader->lengthInSamples == 48000 * 9 / 2);

    options.mode = PlayMode::Pattern;
    options.patternId = "nope";
    CHECK (io::renderToWavFile (*p, options, wav).failed());
}

TEST_CASE ("Integrated loudness matches BS.1770 reference values", "[io][loudness]")
{
    const double fs = 48000.0;
    juce::AudioBuffer<float> sine (2, (int) fs * 5);
    for (int i = 0; i < sine.getNumSamples(); ++i)
    {
        const float v = (float) std::sin (juce::MathConstants<double>::twoPi * 997.0 * i / fs);
        sine.setSample (0, i, v);
        sine.setSample (1, i, v);
    }
    // 0 dBFS 997 Hz sine on both channels reads about 0 LUFS (each channel -3.01)
    CHECK (std::abs (io::integratedLoudness (sine, fs) - 0.0) < 0.2);

    sine.applyGain (0.1f); // -20 dB
    CHECK (std::abs (io::integratedLoudness (sine, fs) + 20.0) < 0.2);

    sine.clear();
    CHECK (io::integratedLoudness (sine, fs) == -100.0);
}

TEST_CASE ("MIDI export and import round trip", "[io][midi]")
{
    TempDir tmp;
    registerCoreBuiltins();
    auto p = Project::createDefault();
    p->setBpm (97.0, nullptr);
    p->setTimeSig (3, 4, nullptr);
    auto drums = p->addChannel ("Drums", "builtin:testtone", nullptr);
    auto bass = p->addChannel ("Bass", "builtin:testtone", nullptr);
    p->addChannel ("Empty", "builtin:testtone", nullptr);
    auto pattern = p->getCurrentPattern();
    pattern.setLengthTicks (2880, nullptr);
    pattern.getNoteList (drums.getId(), true, nullptr).addNote (0, 240, 36, 1.0f, nullptr);
    pattern.getNoteList (drums.getId(), true, nullptr).addNote (960, 240, 38, 0.5f, nullptr);
    auto n = pattern.getNoteList (bass.getId(), true, nullptr).addNote (480, 1440, 40, 0.75f, nullptr);
    n.setRelease (0.25f, nullptr);

    const auto file = tmp.dir.getChildFile ("pattern.mid");
    io::MidiExportOptions exportOptions;
    exportOptions.song = false;
    REQUIRE (io::exportMidiFile (*p, exportOptions, file).wasOk());

    auto target = Project::createDefault();
    io::MidiImportResult result;
    auto& um = target->getUndoManager();
    um.beginNewTransaction ("Import");
    REQUIRE (io::importMidiFile (*target, file, {}, &um, &result).wasOk());
    CHECK (result.numNotes == 3);
    CHECK (result.channelIds.size() == 2); // the empty channel is not exported
    CHECK (std::abs (target->getBpm() - 97.0) < 0.01);
    CHECK (target->getTimeSigNumerator() == 3);

    auto imported = target->findPattern (result.patternId);
    CHECK (imported.getLengthTicks() == 2880);
    CHECK (target->getCurrentPattern().getId() == result.patternId);
    CHECK (target->findChannel (result.channelIds[0]).getName() == "Drums");
    auto bassNotes = imported.getNoteList (result.channelIds[1], false, nullptr).getNotes();
    REQUIRE (bassNotes.size() == 1);
    CHECK (bassNotes[0].getStart() == 480);
    CHECK (bassNotes[0].getLength() == 1440);
    CHECK (bassNotes[0].getKey() == 40);
    CHECK (std::abs (bassNotes[0].getVelocity() - 0.75f) < 0.01f);
    CHECK (std::abs (bassNotes[0].getRelease() - 0.25f) < 0.01f);

    um.undo(); // the whole import is one step
    CHECK (target->getChannels().empty());
    CHECK (target->getPatterns().size() == 1);
}

TEST_CASE ("MIDI song export uses the playlist", "[io][midi]")
{
    TempDir tmp;
    auto p = beatProject();
    p->addClip ("pattern", p->getCurrentPattern().getId(), 0, 3840, 3840, nullptr);
    const auto file = tmp.dir.getChildFile ("song.mid");
    REQUIRE (io::exportMidiFile (*p, {}, file).wasOk());

    juce::MidiFile midi;
    juce::FileInputStream in (file);
    REQUIRE (midi.readFrom (in));
    REQUIRE (midi.getNumTracks() == 2);
    auto* track = midi.getTrack (1);
    int ons = 0;
    double first = -1.0;
    for (auto* e : *track)
        if (e->message.isNoteOn())
        {
            ++ons;
            if (first < 0.0)
                first = e->message.getTimeStamp();
        }
    CHECK (ons == 4);
    CHECK (first == 3840.0);
}

TEST_CASE ("MIDI import rejects bad files", "[io][midi]")
{
    TempDir tmp;
    auto p = Project::createDefault();
    const auto bad = tmp.dir.getChildFile ("bad.mid");
    bad.replaceWithText ("not midi");
    CHECK (io::importMidiFile (*p, bad, {}, nullptr).failed());
    CHECK (io::importMidiFile (*p, tmp.dir.getChildFile ("missing.mid"), {}, nullptr).failed());
}

TEST_CASE ("Song render length follows tempo automation", "[io][render][automation]")
{
    auto p = beatProject(); // 120 BPM, pattern 2 s at 120
    p->addClip ("pattern", p->getCurrentPattern().getId(), 0, 0, 3840, nullptr);
    p->addClip ("pattern", p->getCurrentPattern().getId(), 0, 3840, 3840, nullptr); // song: 7680 ticks = 4 s at 120 BPM
    auto tempo = p->addAutomation ("tempo", "Tempo", nullptr);
    tempo.addPoint (0, (float) ((60.0 - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)), nullptr).setShape ("hold", nullptr);
    p->addClip ("automation", tempo.getId(), 1, 0, 7680, nullptr);

    io::RenderOptions options;
    options.tailSeconds = 0.0;
    juce::AudioBuffer<float> out;
    REQUIRE (io::renderToBuffer (*p, options, out).wasOk());
    // at 60 BPM the 8 beats take 8 s instead of 4 s
    CHECK (std::abs (out.getNumSamples() / 48000.0 - 8.0) < 0.05);
}
