#include "engine/Engine.h"
#include "engine/TestToneInstrument.h"
#include "io/AppSettings.h"
#include "io/ProjectFile.h"
#include "io/Render.h"

#include <catch2/catch_test_macros.hpp>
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
