#include "instruments/DrumSynth.h"

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <iostream>

using namespace syntra;

namespace
{
constexpr double kRate = 48000.0;

void setParameter (DrumSynth& synth, const char* id, float value)
{
    juce::RangedAudioParameter* parameter = synth.getParameterState().getParameter (id);
    REQUIRE (parameter != nullptr);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

juce::AudioBuffer<float> render (DrumSynth& synth, const juce::MidiBuffer& notes, int total, int blockSize, double rate = kRate)
{
    synth.prepareToPlay (rate, blockSize);
    juce::AudioBuffer<float> result (2, total);
    for (int position = 0; position < total; position += blockSize)
    {
        const int length = juce::jmin (blockSize, total - position);
        juce::AudioBuffer<float> block (result.getArrayOfWritePointers(), 2, position, length);
        juce::MidiBuffer midi;
        midi.addEvents (notes, position, length, -position);
        synth.processBlock (block, midi);
    }
    return result;
}

juce::MidiBuffer createHits (const std::vector<int>& positions, int key = 60)
{
    juce::MidiBuffer midi;
    for (const int position : positions)
    {
        midi.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), position);
        midi.addEvent (juce::MidiMessage::noteOff (1, key), position + 50);
    }
    return midi;
}

double measureFrequency (const juce::AudioBuffer<float>& audio, int start, int length, double rate)
{
    const float* data = audio.getReadPointer (0);
    int first = -1;
    int last = -1;
    int crossings = 0;
    for (int i = start + 1; i < start + length; ++i)
    {
        if (data[i - 1] < 0.0f && data[i] >= 0.0f)
        {
            first = first < 0 ? i : first;
            last = i;
            ++crossings;
        }
    }
    return crossings < 2 ? 0.0 : rate * static_cast<double> (crossings - 1) / static_cast<double> (last - first);
}

void makeTone (DrumSynth& synth)
{
    for (const char* id : {"sweep_amount", "click_level", "drive"})
    {
        setParameter (synth, id, 0.0f);
    }
    setParameter (synth, "body_pitch", 200.0f);
    setParameter (synth, "body_decay", 4000.0f);
}
} // namespace

TEST_CASE ("Every drum preset sounds, stays in range and falls silent", "[drums]")
{
    const juce::StringArray names = DrumSynth::getPresetNames();
    REQUIRE (names.size() > 20);
    for (int i = 0; i < names.size(); ++i)
    {
        INFO (names[i]);
        DrumSynth synth;
        synth.applyPreset (i);
        CHECK (synth.getPresetName() == names[i]);
        const juce::AudioBuffer<float> audio = render (synth, createHits ({100}), 480000, 512);
        CHECK (audio.getMagnitude (0, 100) == 0.0f);
        CHECK (audio.getMagnitude (0, 480000) > 0.3f);
        CHECK (audio.getMagnitude (0, 480000) < 1.1f);
        CHECK (audio.getMagnitude (470000, 10000) == 0.0f);
    }
}

TEST_CASE ("Drums render identically for any block size", "[drums]")
{
    const juce::StringArray names = DrumSynth::getPresetNames();
    for (int preset = 0; preset < names.size(); preset += 3)
    {
        INFO (names[preset]);
        DrumSynth reference;
        reference.applyPreset (preset);
        const juce::MidiBuffer hits = createHits ({33, 2017, 4001});
        const juce::AudioBuffer<float> expected = render (reference, hits, 12000, 512);
        for (const int block : {1, 37, 4096})
        {
            DrumSynth synth;
            synth.applyPreset (preset);
            const juce::AudioBuffer<float> audio = render (synth, hits, 12000, block);
            float difference = 0.0f;
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                difference = juce::jmax (difference, std::abs (audio.getSample (0, i) - expected.getSample (0, i)));
            }
            CHECK (difference < 1.0e-6f);
        }
    }
}

TEST_CASE ("Drums follow the key, the pitch knob and the sample rate", "[drums]")
{
    DrumSynth synth;
    makeTone (synth);
    CHECK (std::abs (measureFrequency (render (synth, createHits ({0}), 24000, 256), 2000, 20000, kRate) - 200.0) < 0.5);
    CHECK (std::abs (measureFrequency (render (synth, createHits ({0}), 48000, 256, 96000.0), 4000, 40000, 96000.0) - 200.0) < 0.5);
    CHECK (std::abs (measureFrequency (render (synth, createHits ({0}, 72), 24000, 256), 2000, 20000, kRate) - 400.0) < 1.0);
    setParameter (synth, "pitch", -12.0f);
    CHECK (std::abs (measureFrequency (render (synth, createHits ({0}), 24000, 256), 2000, 20000, kRate) - 100.0) < 0.5);
    setParameter (synth, "key_tracking", 0.0f);
    CHECK (std::abs (measureFrequency (render (synth, createHits ({0}, 72), 24000, 256), 2000, 20000, kRate) - 100.0) < 0.5);
}

TEST_CASE ("A new hit cuts the old one unless it may ring on", "[drums]")
{
    DrumSynth synth;
    makeTone (synth);
    const juce::AudioBuffer<float> once = render (synth, createHits ({0}), 24000, 256);
    const juce::AudioBuffer<float> cut = render (synth, createHits ({0, 12000}), 24000, 256);
    setParameter (synth, "overlap", 1.0f);
    const juce::AudioBuffer<float> ringing = render (synth, createHits ({0, 12000}), 24000, 256);
    CHECK (cut.getMagnitude (14000, 8000) < once.getMagnitude (0, 8000) * 1.05f);
    CHECK (ringing.getMagnitude (14000, 8000) > cut.getMagnitude (14000, 8000) * 1.3f);

    juce::MidiBuffer stopped = createHits ({0});
    stopped.addEvent (juce::MidiMessage::allSoundOff (1), 6000);
    CHECK (render (synth, stopped, 24000, 256).getMagnitude (6400, 10000) == 0.0f);
}

TEST_CASE ("Drum presets survive saving", "[drums]")
{
    const int index = DrumSynth::getPresetNames().indexOf ("Snare: Classic");
    REQUIRE (index >= 0);
    DrumSynth loaded;
    REQUIRE (restoreProcessorState (loaded, DrumSynth::createState (index)));
    CHECK (loaded.getPresetName() == "Snare: Classic");
    DrumSynth expected;
    expected.applyPreset (index);
    const juce::AudioBuffer<float> first = render (loaded, createHits ({0}), 9600, 256);
    const juce::AudioBuffer<float> second = render (expected, createHits ({0}), 9600, 256);
    CHECK (std::abs (first.getRMSLevel (0, 0, 9600) - second.getRMSLevel (0, 0, 9600)) < 1.0e-4f);
}

TEST_CASE ("Write the drum presets to files", "[.drumfiles]")
{
    const juce::File folder (juce::SystemStats::getEnvironmentVariable ("SYNTRA_DRUM_FOLDER", {}));
    REQUIRE (folder.isDirectory());
    juce::WavAudioFormat format;
    const juce::StringArray names = DrumSynth::getPresetNames();
    for (int i = 0; i < names.size(); ++i)
    {
        DrumSynth synth;
        synth.applyPreset (i);
        const juce::AudioBuffer<float> audio = render (synth, createHits ({0}), 192000, 512);
        const juce::File file = folder.getChildFile (names[i].removeCharacters (":") + ".wav");
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions{}.withSampleRate (kRate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
}
