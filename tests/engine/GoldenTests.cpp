// Golden renders (PLAN §10): demo songs in demo/ rendered and compared with stored fingerprints (loudness, peak and
// the level per octave band), not exact bytes, so float differences between platforms do not matter.
// The demos use only Session A's processors (test tone + built-in effects), so instrument changes do not move them.
//
//   Regenerate the demo files:   syntra-tests "[.generate-demos]"
//   Update the fingerprints:     SYNTRA_UPDATE_GOLDEN=1 syntra-tests "[golden]"
#include "engine/BuiltinProcessor.h"
#include "engine/ProcessorRegistry.h"
#include "io/ProjectFile.h"
#include "io/Render.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
juce::File demoFolder() { return juce::File (SYNTRA_SOURCE_DIR).getChildFile ("demo"); }

/** Sets effect parameters (real units) on a mixer slot through its stored state. */
void setSlot (Project& project, int insert, int slot, const juce::String& type, std::initializer_list<std::pair<const char*, float>> params)
{
    auto s = project.getInsert (insert).setSlotProcessor (slot, "builtin:" + type, nullptr);
    auto proc = createBuiltin (type);
    REQUIRE (proc != nullptr);
    for (auto& [id, value] : params)
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (findParameter (*proc, id));
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }
    s.setProcessorState (encodeProcessorState (*proc), nullptr);
}

void addNotes (Pattern pattern, const Channel& ch, std::initializer_list<std::array<int, 4>> notes) // start, length, key, velocity %
{
    auto list = pattern.getNoteList (ch.getId(), true, nullptr);
    for (auto& n : notes)
        list.addNote (n[0], n[1], n[2], (float) n[3] / 100.0f, nullptr);
}

/** PLAN M3 check: sidechain-compressed bass, automated filter sweep, tempo change in the middle of the song. */
std::unique_ptr<Project> makeProductionDemo()
{
    auto p = Project::createDefault();
    p->setName ("Demo A: production", nullptr);
    p->setBpm (124.0, nullptr);
    auto kick = p->addChannel ("Kick", "builtin:testtone", nullptr);
    auto bass = p->addChannel ("Bass", "builtin:testtone", nullptr);
    auto lead = p->addChannel ("Lead", "builtin:testtone", nullptr);
    kick.setMixerInsert (1, nullptr);
    bass.setMixerInsert (2, nullptr);
    lead.setMixerInsert (3, nullptr);

    auto beat = p->getCurrentPattern();
    beat.setName ("Beat", nullptr);
    beat.setLengthTicks (3840, nullptr);
    addNotes (beat, kick, {{0, 240, 36, 100}, {960, 240, 36, 100}, {1920, 240, 36, 100}, {2880, 240, 36, 100}});
    addNotes (beat, bass, {{0, 900, 40, 90}, {960, 900, 40, 90}, {1920, 900, 43, 90}, {2880, 900, 38, 90}});
    auto melody = p->addPattern ("Melody", nullptr);
    melody.setLengthTicks (3840, nullptr);
    addNotes (melody, lead, {{0, 480, 72, 80}, {480, 480, 76, 70}, {960, 960, 79, 80}, {2400, 480, 77, 70}, {2880, 960, 74, 80}});

    for (int bar = 0; bar < 8; ++bar)
    {
        p->addClip ("pattern", beat.getId(), 0, bar * 3840, 3840, nullptr);
        if (bar >= 2)
            p->addClip ("pattern", melody.getId(), 1, bar * 3840, 3840, nullptr);
    }

    // kick ducks the bass through a sidechain route into a compressor; a filter on the lead; delay + reverb on a send
    p->getInsert (1).addRoute (2, 0.8f, true, nullptr);
    setSlot (*p, 2, 0, "compressor", {{"threshold", -30.0f}, {"ratio", 8.0f}, {"attack", 1.0f}, {"release", 120.0f}});
    {
        auto proc = createBuiltin ("compressor");
        auto* sc = findParameter (*proc, "sidechain");
        REQUIRE (sc != nullptr);
        juce::MemoryBlock mb;
        mb.fromBase64Encoding (p->getInsert (2).getSlot (0).getProcessorState());
        proc->setStateInformation (mb.getData(), (int) mb.getSize());
        sc->setValueNotifyingHost (1.0f);
        p->getInsert (2).getSlot (0).setProcessorState (encodeProcessorState (*proc), nullptr);
    }
    setSlot (*p, 3, 0, "filter", {{"cutoff", 400.0f}, {"resonance", 0.4f}});
    p->getInsert (3).addRoute (4, 0.6f, false, nullptr);
    p->getInsert (3).addRoute (0, 0.8f, false, nullptr);
    setSlot (*p, 4, 0, "delay", {{"feedback", 40.0f}});
    setSlot (*p, 4, 1, "reverb", {{"size", 70.0f}});
    setSlot (*p, 0, 0, "limiter", {{"ceiling", -1.0f}});

    // filter sweep over bars 3-6, tempo 124 -> 140 BPM from bar 5
    auto sweep = p->addAutomation ("insert:3/slot:0/param:cutoff", "Filter sweep", nullptr);
    sweep.addPoint (0, 0.1f, nullptr).setTension (0.4f, nullptr);
    sweep.addPoint (4 * 3840, 0.9f, nullptr);
    p->addClip ("automation", sweep.getId(), 2, 2 * 3840, 4 * 3840, nullptr);
    auto tempo = p->addAutomation ("tempo", "Tempo", nullptr);
    tempo.addPoint (0, (124.0f - 20.0f) / 280.0f, nullptr).setShape ("hold", nullptr);
    tempo.addPoint (4 * 3840, (140.0f - 20.0f) / 280.0f, nullptr).setShape ("hold", nullptr);
    p->addClip ("automation", tempo.getId(), 3, 0, 8 * 3840, nullptr);
    return p;
}

/** Arrangement: several patterns, swing, note expression (pan, fine pitch, slide), a 3/4 section, mixer panning. */
std::unique_ptr<Project> makeArrangementDemo()
{
    auto p = Project::createDefault();
    p->setName ("Demo A: arrangement", nullptr);
    p->setBpm (96.0, nullptr);
    p->setSwing (0.3f, nullptr);
    p->setTimeSigAt (4, 3, 4, nullptr);
    auto keys = p->addChannel ("Keys", "builtin:testtone", nullptr);
    auto hat = p->addChannel ("Hat", "builtin:testtone", nullptr);
    keys.setMixerInsert (1, nullptr);
    hat.setMixerInsert (2, nullptr);
    hat.setVolume (0.5f, nullptr);
    p->getInsert (2).setPan (0.6f, nullptr);
    setSlot (*p, 1, 0, "eq", {{"output", -3.0f}});
    setSlot (*p, 2, 0, "bitcrusher", {{"bits", 8.0f}});

    auto verse = p->getCurrentPattern();
    verse.setName ("Verse", nullptr);
    verse.setLengthTicks (3840, nullptr);
    addNotes (verse, keys, {{0, 1900, 60, 80}, {0, 1900, 64, 70}, {0, 1900, 67, 70}, {1920, 1900, 62, 80}, {1920, 1900, 65, 70}});
    for (int i = 0; i < 8; ++i)
        addNotes (verse, hat, {{i * 480, 120, 96, 60}});
    auto expressive = verse.getNoteList (keys.getId(), false, nullptr).addNote (2880, 960, 69, 0.9f, nullptr);
    expressive.setPan (-0.7f, nullptr);
    expressive.setFinePitch (30.0f, nullptr);
    expressive.setSlide (true, nullptr);

    auto waltz = p->addPattern ("Waltz", nullptr);
    waltz.setLengthTicks (2880, nullptr);
    addNotes (waltz, keys, {{0, 900, 57, 90}, {960, 900, 64, 60}, {1920, 900, 64, 60}});

    for (int bar = 0; bar < 4; ++bar)
        p->addClip ("pattern", verse.getId(), 0, bar * 3840, 3840, nullptr);
    for (int bar = 0; bar < 4; ++bar)
        p->addClip ("pattern", waltz.getId(), 0, 4 * 3840 + bar * 2880, 2880, nullptr);
    return p;
}

std::vector<std::pair<juce::String, std::function<std::unique_ptr<Project>()>>> demos()
{
    return {{"a-production.snt", makeProductionDemo}, {"a-arrangement.snt", makeArrangementDemo}};
}

juce::var fingerprint (const juce::AudioBuffer<float>& audio, double rate)
{
    const auto stats = io::analyse (audio, rate);
    auto* o = new juce::DynamicObject();
    o->setProperty ("seconds", std::round (stats.durationSeconds * 100.0) / 100.0);
    o->setProperty ("peakDb", std::round (stats.peakDb() * 100.0) / 100.0);
    o->setProperty ("rmsDb", std::round (stats.rmsDb() * 100.0) / 100.0);
    o->setProperty ("lufs", std::round (stats.lufs * 100.0) / 100.0);
    juce::Array<juce::var> bands;
    for (auto& [hz, db] : io::octaveSpectrum (audio, rate))
        bands.add (std::round (db * 10.0) / 10.0);
    o->setProperty ("octaveBandsDb", bands);
    return juce::var (o);
}
} // namespace

TEST_CASE ("Generate the demo songs", "[.generate-demos]")
{
    registerCoreBuiltins();
    demoFolder().createDirectory();
    for (auto& [name, make] : demos())
        REQUIRE (demoFolder().getChildFile (name).replaceWithText (make()->toXmlString()));
}

TEST_CASE ("Demo songs render like their golden fingerprints", "[golden]")
{
    registerCoreBuiltins();
    const auto goldenFile = demoFolder().getChildFile ("golden-a.json");
    const bool update = juce::SystemStats::getEnvironmentVariable ("SYNTRA_UPDATE_GOLDEN", {}).isNotEmpty();
    auto golden = juce::JSON::parse (goldenFile);
    auto* updated = new juce::DynamicObject();

    for (auto& [name, make] : demos())
    {
        juce::ignoreUnused (make);
        INFO (name);
        juce::String error;
        auto project = io::loadProject (demoFolder().getChildFile (name), error);
        INFO (error);
        REQUIRE (project != nullptr);

        io::RenderOptions options;
        options.mode = PlayMode::Song;
        options.tailSeconds = 1.0;
        juce::AudioBuffer<float> audio;
        REQUIRE (io::renderToBuffer (*project, options, audio).wasOk());
        const auto fp = fingerprint (audio, options.sampleRate);
        updated->setProperty (name, fp);
        if (update)
            continue;

        const auto expected = golden[juce::Identifier (name)];
        REQUIRE (expected.isObject());
        CHECK (std::abs ((double) fp["seconds"] - (double) expected["seconds"]) < 0.02);
        CHECK (std::abs ((double) fp["rmsDb"] - (double) expected["rmsDb"]) < 0.5);
        CHECK (std::abs ((double) fp["lufs"] - (double) expected["lufs"]) < 0.5);
        CHECK (std::abs ((double) fp["peakDb"] - (double) expected["peakDb"]) < 1.0);
        const auto* bands = fp["octaveBandsDb"].getArray();
        const auto* expectedBands = expected["octaveBandsDb"].getArray();
        REQUIRE (bands != nullptr);
        REQUIRE (expectedBands != nullptr);
        REQUIRE (bands->size() == expectedBands->size());
        for (int i = 0; i < bands->size(); ++i)
            if ((double) (*expectedBands)[i] > -70.0) // quiet bands are mostly noise
            {
                INFO ("band " << i);
                CHECK (std::abs ((double) (*bands)[i] - (double) (*expectedBands)[i]) < 1.5);
            }
    }
    if (update)
        REQUIRE (goldenFile.replaceWithText (juce::JSON::toString (juce::var (updated))));
    else
        delete updated;
}

TEST_CASE ("The production demo's sidechain ducks the bass", "[golden]")
{
    registerCoreBuiltins();
    auto withSidechain = makeProductionDemo();
    auto without = makeProductionDemo();
    for (auto& route : without->getInsert (1).getRoutes())
        if (route.isSidechain())
            without->getInsert (1).removeRoute (route, nullptr);
    io::RenderOptions options;
    options.mode = PlayMode::Song;
    options.endTick = 2 * 3840; // two bars of kick and bass
    options.tailSeconds = 0.0;
    juce::AudioBuffer<float> a, b;
    REQUIRE (io::renderToBuffer (*withSidechain, options, a).wasOk());
    REQUIRE (io::renderToBuffer (*without, options, b).wasOk());
    // the kick is the same in both; the bass is quieter while the kick plays
    CHECK (io::analyse (a, 48000.0).rmsDb() < io::analyse (b, 48000.0).rmsDb() - 1.0f);
}
