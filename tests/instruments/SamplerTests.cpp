#include "content/StarterKit.h"
#include "instruments/Sampler.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct KitFixture
{
    KitFixture() { REQUIRE (createStarterKit (folder.getFile())); }
    ~KitFixture() { folder.getFile().deleteRecursively(); }

    juce::File get (const juce::String& name) const { return folder.getFile().getChildFile (name + ".wav"); }

    juce::TemporaryFile folder;
};

void setParameter (Sampler& sampler, const char* id, float value)
{
    juce::RangedAudioParameter* parameter = sampler.getParameterState().getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

juce::AudioBuffer<float> render (Sampler& sampler, int blockSize, int key, int noteOff)
{
    constexpr int total = 24000;
    sampler.prepareToPlay (48000.0, blockSize);
    juce::AudioBuffer<float> result (2, total);
    for (int position = 0; position < total; position += blockSize)
    {
        const int length = juce::jmin (blockSize, total - position);
        juce::AudioBuffer<float> block (result.getArrayOfWritePointers(), 2, position, length);
        juce::MidiBuffer midi;
        if (position <= 100 && 100 < position + length)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 100 - position);
        }
        if (position <= noteOff && noteOff < position + length)
        {
            midi.addEvent (juce::MidiMessage::noteOff (1, key), noteOff - position);
        }
        sampler.processBlock (block, midi);
    }

    return result;
}
} // namespace

TEST_CASE ("The sampler plays its file identically for any block size", "[sampler]")
{
    const KitFixture kit;
    Sampler sampler;
    REQUIRE (sampler.loadFile (kit.get ("Kick")));
    const juce::AudioBuffer<float> small = render (sampler, 64, 60, 5000);
    const juce::AudioBuffer<float> large = render (sampler, 4096, 60, 5000);
    CHECK (small.getMagnitude (0, 100) == 0.0f);
    CHECK (small.getMagnitude (100, 4000) > 0.2f);
    for (int i = 0; i < small.getNumSamples(); ++i)
    {
        REQUIRE (std::abs (small.getSample (0, i) - large.getSample (0, i)) < 1.0e-6f);
    }
}

TEST_CASE ("One-shot ignores note-off and held mode follows it", "[sampler]")
{
    const KitFixture kit;
    Sampler sampler;
    REQUIRE (sampler.loadFile (kit.get ("Crash")));
    CHECK (render (sampler, 256, 60, 2000).getMagnitude (8000, 2000) > 0.01f);
    setParameter (sampler, "oneshot", 0.0f);
    CHECK (render (sampler, 256, 60, 2000).getMagnitude (8000, 2000) == 0.0f);
}

TEST_CASE ("The sampler state remembers the file", "[sampler]")
{
    const KitFixture kit;
    Sampler sampler;
    REQUIRE (restoreProcessorState (sampler, Sampler::createState (kit.get ("Clap"))));
    CHECK (sampler.getFile() == kit.get ("Clap"));
    CHECK (render (sampler, 256, 72, 5000).getMagnitude (0, 24000) > 0.1f);

    CHECK_FALSE (sampler.loadFile (kit.get ("Missing")));
    CHECK (render (sampler, 256, 60, 5000).getMagnitude (0, 24000) == 0.0f);
}

TEST_CASE ("Extreme notes, reverse and looping stay in range", "[sampler]")
{
    const KitFixture kit;
    Sampler sampler;
    REQUIRE (sampler.loadFile (kit.get ("Rim")));
    setParameter (sampler, "loop", 1.0f);
    setParameter (sampler, "start", 0.9f);
    setParameter (sampler, "end", 0.2f);
    for (const float reverse : {0.0f, 1.0f})
    {
        setParameter (sampler, "reverse", reverse);
        for (const int key : {0, 60, 127})
        {
            const juce::AudioBuffer<float> audio = render (sampler, 512, key, 20000);
            CHECK (std::isfinite (audio.getRMSLevel (0, 0, audio.getNumSamples())));
            CHECK (audio.getMagnitude (0, audio.getNumSamples()) < 2.0f);
        }
    }
}

TEST_CASE ("Notes on their own MIDI channel can be panned and bent", "[sampler]")
{
    const KitFixture kit;
    Sampler sampler;
    REQUIRE (sampler.loadFile (kit.get ("Crash")));
    const juce::AudioBuffer<float> octave = render (sampler, 512, 72, 23000);

    sampler.prepareToPlay (48000.0, 24000);
    juce::AudioBuffer<float> bent (2, 24000);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (4, 10, 127), 0);
    midi.addEvent (juce::MidiMessage::pitchWheel (4, 8192 + 8192 * 12 / 48), 0);
    midi.addEvent (juce::MidiMessage::noteOn (4, 60, 0.8f), 100);
    sampler.processBlock (bent, midi);

    CHECK (bent.getMagnitude (0, 0, 24000) < 1.0e-6f);
    float difference = 0.0f;
    for (int i = 0; i < 20000; ++i)
    {
        difference = juce::jmax (difference, std::abs (bent.getSample (1, i) - octave.getSample (1, i)));
    }
    CHECK (difference < 0.01f);
}
