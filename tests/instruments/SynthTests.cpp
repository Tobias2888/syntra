#include "instruments/Synth.h"

#include <catch2/catch_test_macros.hpp>
#include <juce_dsp/juce_dsp.h>

#include <iostream>

using namespace syntra;

namespace
{
constexpr double kRate = 48000.0;

void setParameter (Synth& synth, const char* id, float value)
{
    juce::RangedAudioParameter* parameter = synth.getParameterState().getParameter (id);
    REQUIRE (parameter != nullptr);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

juce::AudioBuffer<float> render (Synth& synth, const juce::MidiBuffer& notes, int total, int blockSize, double rate = kRate)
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

juce::MidiBuffer createNote (int key, int start, int end, int channel = 1)
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (channel, key, 0.8f), start);
    midi.addEvent (juce::MidiMessage::noteOff (channel, key), end);
    return midi;
}

double measureFrequency (const juce::AudioBuffer<float>& audio, int start, int length)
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

    return crossings < 2 ? 0.0 : kRate * static_cast<double> (crossings - 1) / static_cast<double> (last - first);
}

float measureRms (const juce::AudioBuffer<float>& audio, int start, int length) { return audio.getRMSLevel (0, start, length); }

void makePure (Synth& synth)
{
    setParameter (synth, "osc1_wave", 3.0f);
    setParameter (synth, "filter_type", 0.0f);
}
} // namespace

TEST_CASE ("Every synth preset sounds, stays in range and falls silent", "[synth]")
{
    const juce::StringArray names = Synth::getPresetNames();
    REQUIRE (names.size() > 10);
    for (int i = 0; i < names.size(); ++i)
    {
        INFO (names[i]);
        Synth synth;
        synth.applyPreset (i);
        CHECK (synth.getPresetName() == names[i]);

        juce::MidiBuffer midi;
        for (const int key : {48, 55, 60, 64})
        {
            midi.addEvents (createNote (key, 100, 72000), 0, -1, 0);
        }
        const juce::AudioBuffer<float> audio = render (synth, midi, 240000, 512);
        CHECK (audio.getMagnitude (0, 100) == 0.0f);
        CHECK (audio.getMagnitude (0, 72000) > 0.03f);
        CHECK (audio.getMagnitude (0, 240000) < 1.6f);
        CHECK (audio.getMagnitude (230000, 10000) == 0.0f);
    }
}

TEST_CASE ("The synth renders identically for any block size", "[synth]")
{
    const std::vector<int> blocks{1, 37, 64, 4096};
    for (const int preset : {2, 4, 7, 11})
    {
        juce::MidiBuffer midi = createNote (50, 33, 5000);
        midi.addEvents (createNote (57, 2017, 9001), 0, -1, 0);
        Synth reference;
        reference.applyPreset (preset);
        const juce::AudioBuffer<float> expected = render (reference, midi, 12000, 512);
        for (const int block : blocks)
        {
            Synth synth;
            synth.applyPreset (preset);
            const juce::AudioBuffer<float> audio = render (synth, midi, 12000, block);
            float difference = 0.0f;
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                difference = juce::jmax (difference, std::abs (audio.getSample (0, i) - expected.getSample (0, i)));
            }
            CHECK (difference < 1.0e-6f);
        }
    }
}

TEST_CASE ("Notes are in tune at every sample rate and follow bends and glides", "[synth]")
{
    Synth synth;
    makePure (synth);
    CHECK (std::abs (measureFrequency (render (synth, createNote (69, 0, 48000), 48000, 256), 4800, 38400) - 440.0) < 0.5);
    CHECK (std::abs (measureFrequency (render (synth, createNote (69, 0, 96000), 96000, 256, 96000.0), 9600, 76800) - 220.0) < 0.5);

    juce::MidiBuffer bent;
    bent.addEvent (juce::MidiMessage::pitchWheel (3, 8192 + 8192 * 12 / 48), 0);
    bent.addEvents (createNote (57, 0, 48000, 3), 0, -1, 0);
    CHECK (std::abs (measureFrequency (render (synth, bent, 48000, 256), 4800, 38400) - 440.0) < 1.0);

    setParameter (synth, "voice_mode", 2.0f);
    setParameter (synth, "glide", 500.0f);
    juce::MidiBuffer slide = createNote (57, 0, 60000);
    slide.addEvents (createNote (69, 10000, 48000), 0, -1, 0);
    const juce::AudioBuffer<float> audio = render (synth, slide, 48000, 256);
    const double middle = measureFrequency (audio, 20000, 3000);
    CHECK (middle > 250.0);
    CHECK (middle < 400.0);
    CHECK (std::abs (measureFrequency (audio, 38000, 9000) - 440.0) < 1.0);
}

TEST_CASE ("Panning a single note on its own MIDI channel leaves other notes alone", "[synth]")
{
    Synth synth;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (2, 10, 127), 0);
    midi.addEvents (createNote (60, 0, 20000, 2), 0, -1, 0);
    const juce::AudioBuffer<float> right = render (synth, midi, 20000, 256);
    CHECK (right.getMagnitude (0, 0, 20000) < 0.001f);
    CHECK (right.getMagnitude (1, 0, 20000) > 0.05f);

    midi.addEvents (createNote (60, 0, 20000, 1), 0, -1, 0);
    CHECK (render (synth, midi, 20000, 256).getMagnitude (0, 0, 20000) > 0.05f);
}

TEST_CASE ("Filters remove what they should", "[synth]")
{
    const auto measure = [] (float type, float cutoff, int key)
    {
        Synth synth;
        setParameter (synth, "osc1_wave", 3.0f);
        setParameter (synth, "filter_type", type);
        setParameter (synth, "filter_cutoff", cutoff);
        return measureRms (render (synth, createNote (key, 0, 48000), 48000, 256), 24000, 20000);
    };
    const float open = measure (0.0f, 1000.0f, 69);
    CHECK (measure (1.0f, 8000.0f, 69) > open * 0.8f);
    CHECK (measure (1.0f, 110.0f, 69) < open * 0.1f);
    CHECK (measure (2.0f, 110.0f, 69) < open * 0.01f);
    CHECK (measure (3.0f, 1760.0f, 69) < open * 0.1f);
    CHECK (measure (4.0f, 1760.0f, 69) < open * 0.01f);
    CHECK (measure (5.0f, 440.0f, 69) > open * 0.8f);
    CHECK (measure (6.0f, 440.0f, 69) < open * 0.05f);
}

TEST_CASE ("High notes do not alias audibly", "[synth]")
{
    for (const float wave : {0.0f, 1.0f, 2.0f})
    {
        Synth synth;
        setParameter (synth, "osc1_wave", wave);
        setParameter (synth, "filter_type", 0.0f);
        const juce::AudioBuffer<float> audio = render (synth, createNote (93, 0, 48000), 48000, 256);
        constexpr int order = 15;
        constexpr int size = 1 << order;
        std::vector<float> data (static_cast<size_t> (size * 2), 0.0f);
        std::copy_n (audio.getReadPointer (0, 10000), size, data.begin());
        juce::dsp::WindowingFunction<float> window (size, juce::dsp::WindowingFunction<float>::blackmanHarris);
        window.multiplyWithWindowingTable (data.data(), size);
        juce::dsp::FFT (order).performFrequencyOnlyForwardTransform (data.data());

        float harmonic = 0.0f;
        float other = 0.0f;
        for (int bin = 20; bin < size / 4; ++bin)
        {
            const double position = bin * kRate / size / 1760.0;
            const bool isHarmonic = std::abs (position - std::round (position)) * 1760.0 < 12.0 && position > 0.5;
            float& target = isHarmonic ? harmonic : other;
            target = juce::jmax (target, data[static_cast<size_t> (bin)]);
        }
        INFO ("wave " << wave << " alias " << juce::Decibels::gainToDecibels (other / harmonic));
        CHECK (juce::Decibels::gainToDecibels (other / harmonic) < -38.0f);
    }
}

TEST_CASE ("Mono returns to the held note and stopping is immediate", "[synth]")
{
    Synth synth;
    makePure (synth);
    setParameter (synth, "voice_mode", 1.0f);
    setParameter (synth, "amp_release", 5000.0f);
    juce::MidiBuffer midi = createNote (57, 0, 60000);
    midi.addEvents (createNote (69, 10000, 20000), 0, -1, 0);
    midi.addEvent (juce::MidiMessage::allNotesOff (1), 40000);
    midi.addEvent (juce::MidiMessage::allSoundOff (1), 40000);
    const juce::AudioBuffer<float> audio = render (synth, midi, 48000, 256);
    CHECK (std::abs (measureFrequency (audio, 12000, 7000) - 440.0) < 1.5);
    CHECK (std::abs (measureFrequency (audio, 24000, 14000) - 220.0) < 1.0);
    CHECK (audio.getMagnitude (41500, 6000) == 0.0f);
}

TEST_CASE ("Extreme settings never blow up", "[synth]")
{
    juce::Random random (7);
    for (int pass = 0; pass < 60; ++pass)
    {
        Synth synth;
        for (juce::AudioProcessorParameter* parameter : synth.getParameters())
        {
            const float value = random.nextInt (3) == 0 ? static_cast<float> (random.nextInt (2)) : random.nextFloat();
            parameter->setValueNotifyingHost (value);
        }

        juce::MidiBuffer midi;
        for (int i = 0; i < 24; ++i)
        {
            midi.addEvents (createNote (random.nextInt (128), i * 500, i * 500 + 3000), 0, -1, 0);
        }
        const double rate = pass % 2 == 0 ? 44100.0 : 192000.0;
        const juce::AudioBuffer<float> audio = render (synth, midi, 16000, 333, rate);
        INFO ("pass " << pass);
        CHECK (std::isfinite (audio.getRMSLevel (0, 0, 16000)));
        CHECK (audio.getMagnitude (0, 16000) < 40.0f);
    }
}

TEST_CASE ("The synth state keeps its parameters and preset name", "[synth]")
{
    Synth synth;
    REQUIRE (restoreProcessorState (synth, Synth::createState (4)));
    CHECK (synth.getPresetName() == Synth::getPresetNames()[4]);
    CHECK (synth.getParameterState().getRawParameterValue ("unison_voices")->load() == 7.0f);
}

TEST_CASE ("Synth loudness", "[.][benchmark]")
{
    for (int i = 0; i < Synth::getPresetNames().size(); ++i)
    {
        Synth synth;
        synth.applyPreset (i);
        const juce::AudioBuffer<float> audio = render (synth, createNote (i < 4 ? 40 : 60, 0, 96000), 96000, 512);
        std::cout << Synth::getPresetNames()[i] << ": peak " << juce::Decibels::gainToDecibels (audio.getMagnitude (0, 96000))
                  << " dB, rms " << juce::Decibels::gainToDecibels (measureRms (audio, 0, 48000)) << " dB" << std::endl;
    }
}

TEST_CASE ("Synth speed", "[.][benchmark]")
{
    Synth synth;
    synth.applyPreset (4);
    juce::MidiBuffer midi;
    for (int i = 0; i < Synth::kNumVoices; ++i)
    {
        midi.addEvent (juce::MidiMessage::noteOn (1, 40 + i * 2, 0.8f), 0);
    }
    const double start = juce::Time::getMillisecondCounterHiRes();
    render (synth, midi, 480000, 512);
    std::cout << "16 voices, 7x unison: " << (juce::Time::getMillisecondCounterHiRes() - start) / 100.0 << "% of real time" << std::endl;
}
