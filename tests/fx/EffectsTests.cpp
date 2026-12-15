#include "engine/Engine.h"
#include "engine/ProcessorRegistry.h"
#include "engine/TestToneInstrument.h"
#include "fx/Effects.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
constexpr double kRate = 48000.0;

juce::AudioBuffer<float> testSignal (int numSamples, float amplitude = 0.5f, double freq = 440.0, float noise = 0.05f)
{
    juce::AudioBuffer<float> b (2, numSamples);
    juce::Random r (42);
    for (int i = 0; i < numSamples; ++i)
    {
        const float s = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / kRate);
        b.setSample (0, i, s + noise * (r.nextFloat() - 0.5f));
        b.setSample (1, i, s * 0.8f);
    }
    return b;
}

/** Runs `input` through a fresh effect in blocks of `blockSize`. */
juce::AudioBuffer<float> run (const juce::String& typeId, const juce::AudioBuffer<float>& input, int blockSize,
                              std::function<void (juce::AudioProcessor&)> setup = {})
{
    auto proc = createBuiltin (typeId);
    REQUIRE (proc != nullptr);
    if (setup)
        setup (*proc);
    proc->prepareToPlay (kRate, 512);
    const int channels = juce::jmax (2, proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels());
    juce::AudioBuffer<float> out (2, input.getNumSamples());
    juce::AudioBuffer<float> work (channels, blockSize);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < input.getNumSamples(); pos += blockSize)
    {
        const int n = juce::jmin (blockSize, input.getNumSamples() - pos);
        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), channels, n);
        view.clear();
        for (int c = 0; c < 2; ++c)
            view.copyFrom (c, 0, input, c, pos, n);
        proc->processBlock (view, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, pos, view, c, 0, n);
    }
    return out;
}

void setParam (juce::AudioProcessor& p, const juce::String& id, float value)
{
    auto& state = dynamic_cast<BuiltinProcessor&> (p).getParameterState();
    auto* param = state.getParameter (id);
    REQUIRE (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

float rmsDb (const juce::AudioBuffer<float>& b, int start, int num)
{
    return juce::Decibels::gainToDecibels (b.getRMSLevel (0, start, num), -120.0f);
}
} // namespace

TEST_CASE ("Every built-in effect is finite and independent of the block size", "[fx]")
{
    registerCoreBuiltins();
    const auto input = testSignal (12000);
    int effects = 0;
    for (auto& info : getBuiltins())
    {
        if (info.kind != ProcessorKind::Effect || info.category == "Test") // test-only processors registered by other tests
            continue;
        ++effects;
        INFO ("effect: " << info.typeId);
        const auto a = run (info.typeId, input, 1);
        const auto b = run (info.typeId, input, 64);
        const auto c = run (info.typeId, input, 4096);
        float maxDiff = 0.0f;
        bool finite = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < input.getNumSamples(); ++i)
            {
                finite &= std::isfinite (a.getSample (ch, i));
                maxDiff = juce::jmax (maxDiff, std::abs (a.getSample (ch, i) - b.getSample (ch, i)),
                                      std::abs (a.getSample (ch, i) - c.getSample (ch, i)));
            }
        CHECK (finite);
        CHECK (maxDiff < 1e-5f);
        CHECK (a.getMagnitude (0, input.getNumSamples()) > 0.01f);
        CHECK (a.getMagnitude (0, input.getNumSamples()) < 8.0f);
    }
    CHECK (effects == 12);
}

TEST_CASE ("EQ boosts and cuts where it should", "[fx]")
{
    registerCoreBuiltins();
    const auto tone1k = testSignal (24000, 0.25f, 1000.0, 0.0f);
    const auto boosted = run ("eq", tone1k, 512,
                              [] (juce::AudioProcessor& p)
                              {
                                  setParam (p, "b4_type", 1); // peak
                                  setParam (p, "b4_freq", 1000.0f);
                                  setParam (p, "b4_gain", 12.0f);
                              });
    CHECK (std::abs ((rmsDb (boosted, 12000, 12000) - rmsDb (tone1k, 12000, 12000)) - 12.0f) < 1.0f);

    const auto tone100 = testSignal (24000, 0.25f, 100.0, 0.0f);
    const auto cut = run ("eq", tone100, 512,
                          [] (juce::AudioProcessor& p)
                          {
                              setParam (p, "b1_type", 4); // low cut
                              setParam (p, "b1_freq", 1000.0f);
                          });
    CHECK (rmsDb (cut, 12000, 12000) < rmsDb (tone100, 12000, 12000) - 30.0f);

    fx::ParametricEq eq;
    eq.prepareToPlay (kRate, 512);
    CHECK (std::abs (eq.responseDb (1000.0)) < 0.01); // flat by default
}

TEST_CASE ("Dynamics: compressor, limiter and gate", "[fx]")
{
    registerCoreBuiltins();
    const auto loud = testSignal (48000, 0.9f);
    const auto compressed = run ("compressor", loud, 512,
                                 [] (juce::AudioProcessor& p)
                                 {
                                     setParam (p, "threshold", -24.0f);
                                     setParam (p, "ratio", 8.0f);
                                 });
    CHECK (rmsDb (compressed, 24000, 24000) < rmsDb (loud, 24000, 24000) - 10.0f);

    const auto limited = run ("limiter", loud, 512,
                              [] (juce::AudioProcessor& p)
                              {
                                  setParam (p, "gain", 12.0f);
                                  setParam (p, "ceiling", -6.0f);
                              });
    CHECK (limited.getMagnitude (0, limited.getNumSamples()) <= juce::Decibels::decibelsToGain (-6.0f) + 1e-4f);

    const auto quiet = testSignal (48000, 0.001f, 440.0, 0.0f);
    const auto gated = run ("gate", quiet, 512);
    CHECK (gated.getMagnitude (0, 24000, 24000) < 1e-4f); // -60 dBFS is below the -40 dB threshold
    const auto open = run ("gate", loud, 512);
    CHECK (std::abs (rmsDb (open, 24000, 24000) - rmsDb (loud, 24000, 24000)) < 0.5f);

    fx::CompressorFx comp;
    CHECK (comp.getTotalNumInputChannels() == 4); // main + sidechain
}

TEST_CASE ("Delay repeats after the set time", "[fx]")
{
    registerCoreBuiltins();
    juce::AudioBuffer<float> impulse (2, 24000);
    impulse.clear();
    impulse.setSample (0, 0, 1.0f);
    impulse.setSample (1, 0, 1.0f);
    const auto out = run ("delay", impulse, 512,
                          [] (juce::AudioProcessor& p)
                          {
                              setParam (p, "sync", 0.0f);
                              setParam (p, "time", 100.0f); // 4800 samples
                              setParam (p, "lowcut", 20.0f);
                              setParam (p, "highcut", 20000.0f);
                          });
    CHECK (out.getMagnitude (0, 100, 4600) < 1e-3f);
    CHECK (out.getMagnitude (0, 4790, 30) > 0.2f);  // first echo
    CHECK (out.getMagnitude (0, 9590, 30) > 0.05f); // second echo (feedback)
}

TEST_CASE ("Effects in a mixer slot change what the engine plays", "[fx][engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
    ch.setMixerInsert (1, nullptr);
    Engine engine (project->getState(), project->getUndoManager(), {false, kRate, 512});

    auto measure = [&]
    {
        engine.rebuildNow();
        juce::AudioBuffer<float> out (2, 512);
        engine.renderOffline (out); // ramps
        engine.previewNote (ch.getId(), 69, 1.0f, true);
        juce::AudioBuffer<float> b (2, 9600);
        engine.renderOffline (b);
        engine.previewNote (ch.getId(), 69, 0.0f, false);
        juce::AudioBuffer<float> tail (2, 48000);
        engine.renderOffline (tail);
        return rmsDb (b, 4800, 4800);
    };

    const float dry = measure();
    auto slot = project->getInsert (1).setSlotProcessor (0, "builtin:eq", nullptr);
    engine.rebuildNow();
    auto* eq = engine.getSlotProcessor (1, 0);
    REQUIRE (eq != nullptr);
    setParam (*eq, "output", -12.0f);
    CHECK (std::abs (measure() - (dry - 12.0f)) < 0.5f);

    slot.setBypassed (true, nullptr);
    CHECK (std::abs (measure() - dry) < 0.5f);

    slot.setBypassed (false, nullptr);
    slot.setMix (0.0f, nullptr); // fully dry
    CHECK (std::abs (measure() - dry) < 0.5f);

    project->getInsert (1).clearSlot (0, nullptr);
    engine.rebuildNow();
    CHECK (engine.getSlotProcessor (1, 0) == nullptr);
}

TEST_CASE ("Sidechain routes duck the target insert", "[fx][engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto kick = project->addChannel ("Kick", "builtin:testtone", nullptr);
    kick.setMixerInsert (1, nullptr);
    auto bass = project->addChannel ("Bass", "builtin:testtone", nullptr);
    bass.setMixerInsert (2, nullptr);
    project->getInsert (2).setSlotProcessor (0, "builtin:compressor", nullptr);
    Engine engine (project->getState(), project->getUndoManager(), {false, kRate, 512});
    engine.rebuildNow();
    auto* comp = engine.getSlotProcessor (2, 0);
    REQUIRE (comp != nullptr);
    setParam (*comp, "sidechain", 1.0f);
    setParam (*comp, "threshold", -40.0f);
    setParam (*comp, "ratio", 20.0f);
    setParam (*comp, "attack", 1.0f);

    auto bassLevel = [&] (bool kickPlaying)
    {
        engine.rebuildNow();
        juce::AudioBuffer<float> b (2, 512);
        engine.renderOffline (b);
        engine.previewNote (bass.getId(), 45, 1.0f, true);
        if (kickPlaying)
            engine.previewNote (kick.getId(), 69, 1.0f, true);
        juce::AudioBuffer<float> out (2, 9600);
        engine.renderOffline (out);
        engine.getInsertMeter (2);
        engine.renderOffline (out);
        const float level = engine.getInsertMeter (2).rmsL;
        engine.previewNote (bass.getId(), 45, 0.0f, false);
        engine.previewNote (kick.getId(), 69, 0.0f, false);
        juce::AudioBuffer<float> tail (2, 48000);
        engine.renderOffline (tail);
        return juce::Decibels::gainToDecibels (level, -120.0f);
    };

    const float alone = bassLevel (false);
    const float noRouteWithKick = bassLevel (true);
    CHECK (std::abs (alone - noRouteWithKick) < 0.5f); // without a sidechain route the kick does not matter

    project->getInsert (1).addRoute (2, 0.8f, true, nullptr);
    const float ducked = bassLevel (true);
    CHECK (ducked < alone - 6.0f);
    CHECK (std::abs (bassLevel (false) - alone) < 0.5f); // no kick, no ducking
}

TEST_CASE ("Knob movements are recorded into automation while recording in song mode", "[automation][engine]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr); // 1920 ticks per second
    auto ch = project->addChannel ("Pad", "builtin:testtone", nullptr);
    project->getInsert (1).setSlotProcessor (0, "builtin:eq", nullptr);
    Engine engine (project->getState(), project->getUndoManager(), {false, kRate, 512});
    engine.rebuildNow();
    auto* eq = engine.getSlotProcessor (1, 0);
    REQUIRE (eq != nullptr);

    auto render = [&] (double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * kRate));
        engine.renderOffline (b);
    };

    // not armed: nothing is recorded
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    render (0.1);
    ch.setVolume (0.3f, nullptr);
    CHECK (project->getAutomations().empty());
    engine.stop();
    render (0.01);

    engine.setRecordArmed (true);
    engine.setPositionTicks (0);
    engine.play();
    render (0.5);
    ch.setVolume (0.2f, nullptr); // fader move at 0.5 s
    render (0.5);
    setParam (*eq, "output", 6.0f); // knob move at 1.0 s
    render (0.25);
    setParam (*eq, "output", -6.0f);
    engine.stop();
    render (0.01);

    auto automations = project->getAutomations();
    REQUIRE (automations.size() == 2);
    Automation volume, eqOut;
    for (auto& a : automations)
        (a.getTarget().endsWith ("/volume") ? volume : eqOut) = a;
    CHECK (volume.getTarget() == "channel:" + ch.getId() + "/volume");
    CHECK (eqOut.getTarget() == "insert:1/slot:0/param:output");

    auto clipOf = [&] (const Automation& a)
    {
        for (auto& c : project->getClips())
            if (c.getRefId() == a.getId())
                return c;
        return Clip();
    };
    CHECK (std::abs (clipOf (volume).getStart() - 960) <= 30);
    REQUIRE (volume.getPoints().size() == 1);
    CHECK (std::abs (volume.getPoints()[0].getValue() - 0.2f) < 1e-3f);
    CHECK (std::abs (clipOf (eqOut).getStart() - 1920) <= 30);
    auto eqPoints = eqOut.getPoints();
    REQUIRE (eqPoints.size() == 2);
    CHECK (std::abs (eqPoints[1].getTick() - 480) <= 30); // 0.25 s later, relative to the clip
    CHECK (clipOf (eqOut).getLength() >= eqPoints[1].getTick());

    // automation playback is not recorded again
    engine.setPositionTicks (0);
    engine.play();
    render (2.0);
    engine.stop();
    render (0.01);
    CHECK (project->getAutomations().size() == 2);
}
