#include "engine/Engine.h"
#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
juce::AudioBuffer<float> sineInput (int numSamples)
{
    juce::AudioBuffer<float> input (2, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        input.setSample (0, i, 0.5f * std::sin ((float) i * 0.05f));
        input.setSample (1, i, 0.25f * std::sin ((float) i * 0.05f));
    }
    return input;
}
} // namespace

TEST_CASE ("InputChannels parses an insert's input selection", "[engine][record]")
{
    auto stereo = InputChannels::parse ("");
    CHECK ((stereo.left == 0 && stereo.right == 1));
    auto mono = InputChannels::parse ("3");
    CHECK ((mono.left == 2 && mono.right == -1));
    auto pair = InputChannels::parse ("3-4");
    CHECK ((pair.left == 2 && pair.right == 3));
}

TEST_CASE ("Recording an armed insert creates an audio clip", "[engine][record]")
{
    registerCoreBuiltins();
    juce::TemporaryFile folder;
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr); // 1 s = 1920 ticks
    project->getInsert (1).setArmed (true, nullptr);
    project->getInsert (2).setArmed (true, nullptr);
    project->getInsert (2).setInputDevice ("2", nullptr); // mono, device input 2

    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512});
    engine.setRecordingFolder (folder.getFile());
    engine.setPlayMode (PlayMode::Song);
    engine.setRecordArmed (true);
    engine.rebuildNow();
    engine.updateAudioRecording(); // prepares the take

    juce::AudioBuffer<float> out (2, 48000);
    const auto input = sineInput (48000);
    engine.play();
    engine.renderOffline (out, input);
    CHECK (out.getMagnitude (0, 0, 48000) > 0.1f); // armed inserts let us hear the input

    engine.stop();
    juce::AudioBuffer<float> rest (2, 64);
    engine.renderOffline (rest, sineInput (64)); // stopped: not recorded
    engine.updateAudioRecording();

    auto clips = project->getClips();
    REQUIRE (clips.size() == 2);
    std::sort (clips.begin(), clips.end(), [] (const Clip& a, const Clip& b) { return a.getMixerInsert() < b.getMixerInsert(); });
    for (auto& clip : clips)
    {
        CHECK (clip.getKind() == "audio");
        CHECK (clip.getStart() == 0);
        CHECK (clip.getLength() == 1920);
        CHECK (clip.getOffset() == 0);
    }
    CHECK (clips[0].getMixerInsert() == 1);
    CHECK (clips[1].getMixerInsert() == 2);
    CHECK (clips[0].getTrack() != clips[1].getTrack());

    // the files hold what came in: stereo inputs 1-2 and mono input 2
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto readFile = [&] (const Clip& clip)
    {
        const auto file = juce::File (project->findAudioFile (clip.getRefId()).getPath());
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        REQUIRE (reader != nullptr);
        juce::AudioBuffer<float> data ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&data, 0, data.getNumSamples(), 0, true, true);
        return data;
    };
    const auto stereoTake = readFile (clips[0]);
    CHECK (stereoTake.getNumChannels() == 2);
    CHECK (stereoTake.getNumSamples() == 48000);
    CHECK (std::abs (stereoTake.getSample (0, 1000) - input.getSample (0, 1000)) < 1.0e-4f);
    CHECK (std::abs (stereoTake.getSample (1, 1000) - input.getSample (1, 1000)) < 1.0e-4f);
    const auto monoTake = readFile (clips[1]);
    CHECK (monoTake.getNumChannels() == 1);
    CHECK (std::abs (monoTake.getSample (0, 1000) - input.getSample (1, 1000)) < 1.0e-4f);

    // one undo step removes the take
    project->getUndoManager().undo();
    CHECK (project->getClips().empty());
}

TEST_CASE ("Recording latency shifts the take; nothing is recorded in pattern mode", "[engine][record]")
{
    registerCoreBuiltins();
    juce::TemporaryFile folder;
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr); // 25 samples per tick
    project->getInsert (1).setArmed (true, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512});
    engine.setRecordingFolder (folder.getFile());
    engine.setRecordingLatency (250);
    engine.setRecordArmed (true);
    engine.updateAudioRecording();

    juce::AudioBuffer<float> out (2, 4800);
    engine.setPlayMode (PlayMode::Pattern);
    engine.play();
    engine.renderOffline (out, sineInput (4800));
    engine.stop();
    engine.renderOffline (out, sineInput (4800));
    engine.updateAudioRecording();
    CHECK (project->getClips().empty());

    engine.setPlayMode (PlayMode::Song);
    engine.setPositionTicks (960);
    engine.play();
    engine.renderOffline (out, sineInput (4800));
    engine.stop();
    juce::AudioBuffer<float> rest (2, 64);
    engine.renderOffline (rest, sineInput (64)); // input as long as the output (it was shorter: read past its end)
    engine.updateAudioRecording();
    auto clips = project->getClips();
    REQUIRE (clips.size() == 1);
    CHECK (clips[0].getStart() == 960);
    CHECK (clips[0].getOffset() == 10);       // 250 samples
    CHECK (clips[0].getLength() == 192 - 10); // 4800 samples minus the latency

    // disarming removes the prepared (empty) file
    engine.setRecordArmed (false);
    engine.updateAudioRecording();
    CHECK (folder.getFile().findChildFiles (juce::File::findFiles, false, "*.wav").size() == 1);
}
