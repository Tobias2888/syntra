#include "TestSoundFont.h"
#include "instruments/SampledInstrument.h"
#include "ui/Localisation.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <iostream>
#include <set>

using namespace syntra;

namespace
{
using Events = std::vector<std::pair<int, juce::MidiMessage>>;

void setParameter (SampledInstrument& instrument, const char* id, float value)
{
    juce::RangedAudioParameter* parameter = instrument.getParameterState().getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

juce::AudioBuffer<float> render (SampledInstrument& instrument, const Events& events, int total = 48000, int blockSize = 512)
{
    instrument.prepareToPlay (48000.0, blockSize);
    juce::AudioBuffer<float> result (2, total);
    for (int position = 0; position < total; position += blockSize)
    {
        const int length = juce::jmin (blockSize, total - position);
        juce::AudioBuffer<float> block (result.getArrayOfWritePointers(), 2, position, length);
        juce::MidiBuffer midi;
        for (const std::pair<int, juce::MidiMessage>& event : events)
        {
            if (event.first >= position && event.first < position + length)
            {
                midi.addEvent (event.second, event.first - position);
            }
        }
        instrument.processBlock (block, midi);
    }
    return result;
}

double measureFrequency (const juce::AudioBuffer<float>& audio, int start, int length)
{
    int crossings = 0;
    for (int i = start + 1; i < start + length; ++i)
    {
        crossings += audio.getSample (0, i - 1) < 0.0f && audio.getSample (0, i) >= 0.0f ? 1 : 0;
    }
    return crossings * 48000.0 / length;
}

juce::MidiMessage noteOn (int key, float velocity = 0.8f) { return juce::MidiMessage::noteOn (1, key, velocity); }
} // namespace

TEST_CASE ("Every instrument has a unique name and a German one", "[multisampler]")
{
    std::set<juce::String> names;
    std::set<int> melodic;
    for (const SoundLibrary::Entry& entry : SoundLibrary::getEntries())
    {
        INFO (entry.name);
        CHECK (names.insert (entry.name).second);
        CHECK (SoundLibrary::findEntry (entry.bank, entry.program) == static_cast<int> (names.size()) - 1);
        if (entry.bank == 0)
        {
            melodic.insert (entry.program);
        }
        setLanguage (Language::German);
        CHECK (juce::translate (juce::String (entry.name), juce::String()).isNotEmpty());
        CHECK (juce::translate (juce::String (entry.group), juce::String()).isNotEmpty());
        setLanguage (Language::English);
    }
    CHECK (names.size() > 150);
    CHECK (melodic.size() == 128);
}

TEST_CASE ("A sampled instrument plays in tune and holds its loop", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    setParameter (instrument, "reverb", 0.0f);
    const juce::AudioBuffer<float> middle = render (instrument, {{100, noteOn (60)}});
    REQUIRE (instrument.isLoaded());
    CHECK (middle.getMagnitude (0, 100) == 0.0f);
    CHECK (middle.getMagnitude (40000, 8000) > 0.05f);
    CHECK (measureFrequency (middle, 24000, 24000) == Catch::Approx (480.0).margin (3.0));

    const juce::AudioBuffer<float> octave = render (instrument, {{100, noteOn (72)}});
    CHECK (measureFrequency (octave, 24000, 24000) == Catch::Approx (960.0).margin (3.0));

    const juce::AudioBuffer<float> bent =
        render (instrument, {{0, juce::MidiMessage::pitchWheel (2, 8192 + 2048)}, {100, juce::MidiMessage::noteOn (2, 60, 0.8f)}});
    CHECK (measureFrequency (bent, 24000, 24000) == Catch::Approx (960.0).margin (3.0));
}

TEST_CASE ("A sampled instrument sounds the same for any block size", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    setParameter (instrument, "tone", 1500.0f);
    setParameter (instrument, "vibrato", 0.5f);
    const Events events{{100, noteOn (60)}, {3001, noteOn (64)}, {9000, juce::MidiMessage::noteOff (1, 60)}, {20011, noteOn (67)}};
    const juce::AudioBuffer<float> small = render (instrument, events, 30000, 37);
    const juce::AudioBuffer<float> large = render (instrument, events, 30000, 4096);
    float difference = 0.0f;
    for (int i = 0; i < small.getNumSamples(); ++i)
    {
        difference = juce::jmax (difference, std::abs (small.getSample (0, i) - large.getSample (0, i)));
    }
    CHECK (small.getMagnitude (0, 30000) > 0.05f);
    CHECK (difference < 1.0e-5f);
}

TEST_CASE ("Notes end when they are released, and the pedal holds them", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    setParameter (instrument, "reverb", 0.0f);
    const juce::MidiMessage off = juce::MidiMessage::noteOff (1, 60);
    const juce::AudioBuffer<float> released = render (instrument, {{0, noteOn (60)}, {10000, off}});
    CHECK (released.getMagnitude (9000, 1000) > 0.05f);
    CHECK (released.getMagnitude (40000, 8000) < 0.001f);

    const juce::AudioBuffer<float> held = render (instrument,
                                                  {{0, juce::MidiMessage::controllerEvent (1, 64, 127)},
                                                   {10, noteOn (60)},
                                                   {10000, off},
                                                   {30000, juce::MidiMessage::controllerEvent (1, 64, 0)}},
                                                  72000);
    CHECK (held.getMagnitude (28000, 1000) > 0.05f);
    CHECK (held.getMagnitude (66000, 6000) < 0.001f);

    const juce::AudioBuffer<float> stopped = render (instrument, {{0, noteOn (60)}, {10000, juce::MidiMessage::allSoundOff (1)}});
    CHECK (stopped.getMagnitude (11000, 4000) < 0.001f);
}

TEST_CASE ("A note can be released after its sound has ended", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    setParameter (instrument, "reverb", 0.0f);
    instrument.setProgram (0, 40);
    const juce::AudioBuffer<float> ended =
        render (instrument, {{0, noteOn (60)}, {20000, juce::MidiMessage::noteOff (1, 60)}, {30000, noteOn (60)}});
    CHECK (ended.getMagnitude (6000, 20000) == 0.0f);
    CHECK (ended.getMagnitude (30000, 4000) > 0.05f);
}

TEST_CASE ("Sounds of one group cut each other off", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    setParameter (instrument, "reverb", 0.0f);
    instrument.setProgram (0, 40);
    const juce::AudioBuffer<float> alone = render (instrument, {{0, noteOn (48)}}, 8000);
    const juce::AudioBuffer<float> cut = render (instrument, {{0, noteOn (48)}, {2000, noteOn (60, 0.02f)}}, 8000);
    CHECK (alone.getMagnitude (4000, 1000) > 0.05f);
    CHECK (cut.getMagnitude (4000, 1000) < 0.005f);
}

TEST_CASE ("Playback can start inside a note and a moved note keeps sounding", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    setParameter (instrument, "reverb", 0.0f);
    instrument.setProgram (0, 40);
    const juce::AudioBuffer<float> late =
        render (instrument, {{0, juce::MidiMessage::controllerEvent (1, kNoteElapsedController, 90)}, {0, noteOn (60)}}, 4000);
    CHECK (late.getMagnitude (0, 400) > 0.05f);
    CHECK (late.getMagnitude (1000, 3000) == 0.0f);

    instrument.setProgram (0, 0);
    const juce::AudioBuffer<float> moved =
        render (instrument,
                {{0, noteOn (60)}, {20000, juce::MidiMessage::controllerEvent (1, kNoteContinuesController, 60)}, {20000, noteOn (72)}});
    CHECK (measureFrequency (moved, 24000, 24000) == Catch::Approx (960.0).margin (3.0));
}

TEST_CASE ("A sampled instrument remembers its sound", "[multisampler]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    REQUIRE (restoreProcessorState (instrument, SampledInstrument::createState (0, 40)));
    CHECK (instrument.getPresetName() == "Violin");
    CHECK (instrument.isLoaded());

    instrument.applyPreset (SoundLibrary::findEntry (0, 0));
    setParameter (instrument, "reverb", 0.5f);
    SampledInstrument copy;
    REQUIRE (restoreProcessorState (copy, encodeProcessorState (instrument)));
    CHECK (copy.getPresetName() == "Grand Piano");
}

TEST_CASE ("A missing or broken sound library is silent and loads later", "[multisampler]")
{
    const juce::TemporaryFile missing (".sf2");
    SoundLibrary& library = SoundLibrary::getInstance();
    library.setFile (missing.getFile());
    SampledInstrument instrument;
    CHECK (render (instrument, {{0, noteOn (60)}}, 4000).getMagnitude (0, 4000) == 0.0f);
    CHECK_FALSE (instrument.isLoaded());

    juce::MemoryBlock noise (5000);
    juce::Random (1).fillBitsRandomly (noise.getData(), noise.getSize());
    noise.copyFrom ("RIFF", 0, 4);
    missing.getFile().replaceWithData (noise.getData(), noise.getSize());
    instrument.reload();
    CHECK_FALSE (instrument.isLoaded());

    const TestSoundFont font;
    instrument.reload();
    CHECK (instrument.isLoaded());
}

TEST_CASE ("Damaged sound libraries never crash", "[multisampler]")
{
    const TestSoundFont font;
    juce::MemoryBlock original;
    REQUIRE (SoundLibrary::getInstance().getFile().loadFileAsData (original));
    const juce::TemporaryFile damaged (".sf2");
    juce::Random random (7);
    for (int round = 0; round < 300; ++round)
    {
        juce::MemoryBlock data (original);
        for (int i = 0; i < 6; ++i)
        {
            const int structure = static_cast<int> (data.getSize()) - 700 + random.nextInt (700);
            data[static_cast<size_t> (structure)] = static_cast<char> (random.nextInt (256));
        }
        if (round % 5 == 0)
        {
            data.setSize (static_cast<size_t> (random.nextInt (static_cast<int> (data.getSize()))));
        }
        damaged.getFile().replaceWithData (data.getData(), data.getSize());
        SoundLibrary::getInstance().setFile ({});
        const SoundFont broken (damaged.getFile());
        for (const SoundFont::Preset& preset : broken.getPresets())
        {
            broken.load (preset.bank, preset.program);
        }
    }
    SUCCEED();
}

TEST_CASE ("A list in a sound library that claims gigabytes is read only as far as the file goes", "[multisampler]")
{
    const TestSoundFont font;
    juce::MemoryBlock original;
    REQUIRE (SoundLibrary::getInstance().getFile().loadFileAsData (original));
    const juce::TemporaryFile damaged (".sf2");
    for (const char* list : {"phdr", "pbag", "pgen", "inst", "ibag", "igen", "shdr"})
    {
        juce::MemoryBlock data (original);
        const char* begin = static_cast<const char*> (data.getData());
        const char* end = begin + data.getSize();
        const int at = static_cast<int> (std::search (begin, end, list, list + 4) - begin);
        REQUIRE (at + 8 < static_cast<int> (data.getSize()));
        const juce::uint32 huge = juce::ByteOrder::swapIfBigEndian (static_cast<juce::uint32> (0xfffffff0u));
        data.copyFrom (&huge, at + 4, 4);
        damaged.getFile().replaceWithData (data.getData(), data.getSize());

        INFO (list);
        const double started = juce::Time::getMillisecondCounterHiRes();
        const SoundFont broken (damaged.getFile());
        for (const SoundFont::Preset& preset : broken.getPresets())
        {
            broken.load (preset.bank, preset.program);
        }
        // Reading a billion made-up records took seconds and gigabytes of memory
        CHECK (juce::Time::getMillisecondCounterHiRes() - started < 2000.0);
    }
}

TEST_CASE ("Real sound library", "[.soundlibrary]")
{
    const juce::String folder = juce::SystemStats::getEnvironmentVariable ("SYNTRA_SOUND_FOLDER", {});
    const juce::String file = juce::SystemStats::getEnvironmentVariable ("SYNTRA_SOUND_LIBRARY", {});
    REQUIRE (juce::File (file).existsAsFile());
    SoundLibrary::getInstance().setFile (juce::File (file));
    const bool isComplete = SoundLibrary::getInstance().isInstalled();
    REQUIRE (isComplete);
    for (const SoundLibrary::Entry& entry : SoundLibrary::getEntries())
    {
        SampledInstrument instrument;
        const double started = juce::Time::getMillisecondCounterHiRes();
        instrument.setProgram (entry.bank, entry.program);
        const double loading = juce::Time::getMillisecondCounterHiRes() - started;
        Events events;
        for (const int offset : {0, 4, 7})
        {
            events.emplace_back (0, noteOn (entry.previewKey + offset, 100.0f / 127.0f));
            events.emplace_back (48000, juce::MidiMessage::noteOff (1, entry.previewKey + offset));
        }
        const juce::AudioBuffer<float> audio = render (instrument, events, 96000);
        INFO (entry.name);
        CHECK (instrument.isLoaded());
        CHECK (audio.getMagnitude (0, 96000) > 0.01f);
        std::cout << juce::String (entry.name).paddedRight (' ', 28) << " load " << juce::String (loading, 0).paddedLeft (' ', 4)
                  << " ms  peak " << juce::String (juce::Decibels::gainToDecibels (audio.getMagnitude (0, 96000)), 1) << " dB  rms "
                  << juce::String (juce::Decibels::gainToDecibels (audio.getRMSLevel (0, 0, 48000)), 1) << " dB  tail "
                  << juce::String (juce::Decibels::gainToDecibels (audio.getRMSLevel (0, 90000, 6000)), 1) << " dB\n";
        if (folder.isEmpty())
            continue;

        const juce::File target = juce::File (folder).getChildFile (juce::String (entry.name) + ".wav");
        target.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = target.createOutputStream();
        juce::WavAudioFormat format;
        const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
    SoundLibrary::getInstance().setFile ({});
}
