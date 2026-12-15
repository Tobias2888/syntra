#include "engine/Engine.h"
#include "engine/Sequence.h"
#include "instruments/Instruments.h"
#include "instruments/Sampler.h"

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <functional>

using namespace syntra;

namespace
{
constexpr int kRate = 48000;

struct SoundFile
{
    SoundFile (double sampleRate, double seconds, const std::function<float (double)>& wave)
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream();
        const std::unique_ptr<juce::AudioFormatWriter> writer =
            format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                .withSampleRate (sampleRate)
                                                .withNumChannels (1)
                                                .withBitsPerSample (32)
                                                .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> audio (1, (int) (sampleRate * seconds));
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            audio.setSample (0, i, wave ((double) i / sampleRate));
        }
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    juce::String getPath() const { return temporary.getFile().getFullPathName(); }

    juce::TemporaryFile temporary{".wav"};
};

struct ClipFixture
{
    explicit ClipFixture (const juce::String& path, juce::int64 start = 0, juce::int64 length = kPpq * 8)
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        project = Project::createDefault();
        project->setBpm (120.0, nullptr);
        project->addClip ("pattern", project->getCurrentPattern().getId(), 1, 0, kPpq * 32, nullptr);
        clip = project->addClip ("audio", project->addAudioFile (path, nullptr).getId(), 0, start, length, nullptr);
    }

    void start()
    {
        engine = std::make_unique<Engine> (project->getState(), project->getUndoManager(), EngineOptions{false, (double) kRate, 512});
        engine->setPlayMode (PlayMode::Song);
        engine->play();
    }

    juce::AudioBuffer<float> render (double seconds)
    {
        juce::AudioBuffer<float> buffer (2, (int) (kRate * seconds));
        engine->renderOffline (buffer);
        return buffer;
    }

    std::unique_ptr<Project> project;
    Clip clip;
    std::unique_ptr<Engine> engine;
};

float ramp (double seconds) { return (float) (seconds / 8.0); }

std::function<float (double)> sine (double frequency)
{
    return [frequency] (double seconds) { return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * seconds); };
}

double measureFrequency (const juce::AudioBuffer<float>& audio, double from, double to)
{
    int count = 0;
    for (int i = (int) (from * kRate) + 1; i < (int) (to * kRate); ++i)
    {
        count += audio.getSample (0, i - 1) < 0.0f && audio.getSample (0, i) >= 0.0f ? 1 : 0;
    }
    return count / (to - from);
}

bool isNear (double value, double expected, double tolerance) { return std::abs (value - expected) <= tolerance; }
} // namespace

TEST_CASE ("Audio clips play the right part of the file", "[engine][audioclips]")
{
    const SoundFile file (kRate, 8.0, ramp);
    ClipFixture song (file.getPath(), kPpq, kPpq * 8);

    SECTION ("from the start of the clip to its end")
    {
        song.clip.setLength (kPpq * 2, nullptr);
        song.start();
        const juce::AudioBuffer<float> audio = song.render (2.0);
        CHECK (audio.getMagnitude (0, 0, kRate / 2) == 0.0f);
        CHECK (isNear (audio.getSample (0, kRate), ramp (0.5), 1.0e-4));
        CHECK (isNear (audio.getSample (1, kRate * 5 / 4), ramp (0.75), 1.0e-4));
        CHECK (audio.getMagnitude (0, kRate * 3 / 2 + 1, kRate / 4) == 0.0f);
    }
    SECTION ("after moving the playhead into the clip")
    {
        song.start();
        song.render (0.1);
        song.engine->setPositionTicks (kPpq * 5);
        CHECK (isNear (song.render (0.5).getSample (0, kRate / 4), ramp (2.25), 1.0e-4));
        song.engine->setPositionTicks (kPpq * 20);
        CHECK (song.render (0.5).getMagnitude (0, 0, kRate / 2) == 0.0f);
    }
    SECTION ("with an offset and volume")
    {
        song.clip.setOffset (kPpq * 2, nullptr);
        song.clip.setGainDb (-6.0f, nullptr);
        song.start();
        CHECK (isNear (song.render (1.5).getSample (0, kRate), ramp (1.5) * 0.5012f, 1.0e-4));
    }
    SECTION ("in a loop that starts inside the clip")
    {
        song.start();
        song.engine->setLoop (kPpq * 3, kPpq * 4);
        const juce::AudioBuffer<float> audio = song.render (1.5);
        CHECK (isNear (audio.getSample (0, kRate / 4), ramp (1.25), 1.0e-4));
        CHECK (isNear (audio.getSample (0, kRate * 3 / 4), ramp (1.25), 1.0e-4));
        CHECK (isNear (audio.getSample (0, kRate * 5 / 4), ramp (1.25), 1.0e-4));
    }
    SECTION ("not when the clip or its track is muted")
    {
        song.clip.setMuted (true, nullptr);
        song.start();
        CHECK (song.render (1.0).getMagnitude (0, 0, kRate) == 0.0f);
        song.clip.setMuted (false, nullptr);
        song.project->getTracks().front().setMuted (true, nullptr);
        song.engine->rebuildNow();
        CHECK (song.render (1.0).getMagnitude (0, 0, kRate) == 0.0f);
    }
}

TEST_CASE ("Resizing an audio clip while it plays does not disturb it", "[engine][audioclips]")
{
    const SoundFile file (kRate, 8.0, ramp);
    ClipFixture song (file.getPath());
    song.start();
    float previous = song.render (1.0).getSample (0, kRate - 1);
    for (int i = 0; i < 10; ++i)
    {
        song.clip.setLength (kPpq * 8 - i * 100, nullptr);
        song.engine->rebuildNow();
        const juce::AudioBuffer<float> audio = song.render (0.05);
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
        {
            const float step = audio.getSample (0, sample) - previous;
            REQUIRE (isNear (step, 1.0 / (8.0 * kRate), 1.0e-5));
            previous = audio.getSample (0, sample);
        }
    }
}

TEST_CASE ("Audio clips change speed and pitch", "[engine][audioclips]")
{
    const double fileRate = kRate;
    const SoundFile file (fileRate, 4.0, sine (440.0));
    ClipFixture song (file.getPath());

    SECTION ("resampling changes both")
    {
        song.clip.setStretchMode ("resample", nullptr);
        song.clip.setSpeed (2.0, nullptr);
        song.start();
        const juce::AudioBuffer<float> audio = song.render (3.0);
        CHECK (isNear (measureFrequency (audio, 0.5, 1.5), 880.0, 2.0));
        CHECK (audio.getMagnitude (0, kRate * 2 + 10, kRate / 2) == 0.0f);
    }
    SECTION ("stretching keeps the pitch")
    {
        song.clip.setStretchMode ("stretch", nullptr);
        song.clip.setSpeed (2.0, nullptr);
        song.start();
        const juce::AudioBuffer<float> audio = song.render (3.0);
        CHECK (isNear (measureFrequency (audio, 0.5, 1.5), 440.0, 4.0));
        CHECK (audio.getRMSLevel (0, kRate / 2, kRate) > 0.2f);
        CHECK (audio.getMagnitude (0, kRate * 2 + 10, kRate / 2) == 0.0f);
    }
    SECTION ("stretching to half speed, an octave higher")
    {
        song.clip.setStretchMode ("stretch", nullptr);
        song.clip.setSpeed (0.5, nullptr);
        song.clip.setPitchSemis (12.0f, nullptr);
        song.start();
        CHECK (isNear (measureFrequency (song.render (3.5), 1.0, 3.0), 880.0, 6.0));
    }
    SECTION ("the drum and voice modes keep the pitch too")
    {
        for (const char* mode : {"transient", "speech"})
        {
            song.clip.setStretchMode (mode, nullptr);
            song.clip.setSpeed (0.8, nullptr);
            song.start();
            const juce::AudioBuffer<float> audio = song.render (3.0);
            CHECK (isNear (measureFrequency (audio, 0.5, 2.5), 440.0, 4.0));
            CHECK (audio.getRMSLevel (0, kRate / 2, kRate) > 0.2f);
        }
    }
    SECTION ("the original mode ignores speed and pitch")
    {
        song.clip.setSpeed (2.0, nullptr);
        song.clip.setPitchSemis (12.0f, nullptr);
        song.start();
        CHECK (isNear (measureFrequency (song.render (2.0), 0.5, 1.5), 440.0, 2.0));
    }
}

TEST_CASE ("Very short sounds can be stretched", "[engine][audioclips]")
{
    const SoundFile file (kRate, 0.02, sine (1000.0));
    ClipFixture song (file.getPath());
    song.clip.setStretchMode ("stretch", nullptr);
    song.clip.setSpeed (0.5, nullptr);
    song.start();
    CHECK (song.render (0.1).getMagnitude (0, 0, kRate / 10) > 0.05f);
}

TEST_CASE ("Files with another sample rate keep their pitch", "[engine][audioclips]")
{
    const SoundFile file (44100.0, 4.0, sine (440.0));
    ClipFixture song (file.getPath());
    song.start();
    CHECK (isNear (measureFrequency (song.render (2.0), 0.5, 1.5), 440.0, 2.0));
}

TEST_CASE ("Audio clips keep their pitch while the tempo changes", "[engine][audioclips][automation]")
{
    const SoundFile file (kRate, 8.0, sine (440.0));
    ClipFixture song (file.getPath(), 0, kPpq * 24);
    Automation tempo = song.project->addAutomation ("tempo", "Tempo", nullptr);
    tempo.addPoint (0, (float) ((60.0 - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)), nullptr);
    tempo.addPoint (kPpq * 16, (float) ((240.0 - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)), nullptr);
    song.project->addClip ("automation", tempo.getId(), 2, 0, kPpq * 16, nullptr);
    song.start();
    const juce::AudioBuffer<float> audio = song.render (5.0);
    CHECK (isNear (measureFrequency (audio, 0.5, 2.0), 440.0, 3.0));
    CHECK (isNear (measureFrequency (audio, 3.0, 4.5), 440.0, 3.0));
}

TEST_CASE ("Audio clips go through their mixer track", "[engine][audioclips][mixer]")
{
    const SoundFile file (kRate, 4.0, sine (440.0));
    ClipFixture song (file.getPath());
    song.clip.setMixerInsert (3, nullptr);
    song.start();
    CHECK (song.render (0.5).getMagnitude (0, 0, kRate / 2) > 0.1f);
    CHECK (song.engine->getInsertMeter (3).peakL > 0.1f);
    song.project->getInsert (3).setMuted (true, nullptr);
    song.engine->rebuildNow();
    song.render (0.1);
    CHECK (song.render (0.5).getMagnitude (0, 0, kRate / 2) == 0.0f);
}

TEST_CASE ("A missing audio file is silent", "[engine][audioclips]")
{
    ClipFixture song ("/does/not/exist.wav");
    song.start();
    CHECK (song.render (0.5).getMagnitude (0, 0, kRate / 2) == 0.0f);
}

TEST_CASE ("The speed of a pattern clip moves its notes closer together", "[sequence][audioclips]")
{
    const std::unique_ptr<Project> project = Project::createDefault();
    const Channel channel = project->addChannel ("Tone", "builtin:testtone", nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (kPpq * 4, nullptr);
    NoteList notes = pattern.getNoteList (channel.getId(), true, nullptr);
    notes.addNote (0, kPpq, 60, 1.0f, nullptr);
    notes.addNote (kPpq * 2, kPpq, 62, 1.0f, nullptr);
    Clip clip = project->addClip ("pattern", pattern.getId(), 0, kPpq * 4, kPpq * 2, nullptr);
    clip.setSpeed (2.0, nullptr);

    const CompiledSequence sequence = compileSong (*project, {{channel.getId(), {0, 0}}}, 0.0f);
    REQUIRE (sequence.events.size() == 4);
    CHECK (sequence.events[0].tick == kPpq * 4);
    CHECK (sequence.events[0].length == kPpq / 2);
    CHECK (sequence.events[1].tick == kPpq * 9 / 2);
    CHECK (sequence.events[2].tick == kPpq * 5);
    CHECK (sequence.events[3].isNoteOff());
    CHECK (sequence.events[3].tick == kPpq * 11 / 2);
}

TEST_CASE ("A sample continues where it should be when its note is moved", "[engine][sampler]")
{
    const SoundFile file (kRate, 8.0, ramp);
    registerCoreBuiltins();
    registerInstrumentBuiltins();
    const std::unique_ptr<Project> project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    Channel channel = project->addChannel ("Sound", makeBuiltinProcessorType (Sampler::kTypeId), nullptr);
    channel.setProcessorState (Sampler::createState (juce::File (file.getPath()), false), nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (kPpq * 16, nullptr);
    NoteList list = pattern.getNoteList (channel.getId(), true, nullptr);
    list.addNote (kPpq, kPpq * 8, 60, 1.0f, nullptr);
    Note note = list.getNotes().front();

    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, (double) kRate, 512});
    engine.play();
    const auto play = [&] (double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (kRate * seconds));
        engine.renderOffline (audio);
        return audio.getSample (0, audio.getNumSamples() - 1);
    };
    const float before = play (1.5);
    REQUIRE (before > 0.01f);
    const double perSecond = before / 1.0;

    SECTION ("sideways")
    {
        note.setStart (0, nullptr);
        engine.rebuildNow();
        CHECK (isNear (play (0.5), perSecond * 2.0, perSecond * 0.02));
    }
    SECTION ("up an octave, where it goes on from the same place at twice the speed")
    {
        note.setKey (72, nullptr);
        engine.rebuildNow();
        CHECK (isNear (play (0.01), perSecond * 1.02, perSecond * 0.02));
        CHECK (isNear (play (0.49), perSecond * 2.0, perSecond * 0.02));
        note.setKey (60, nullptr);
        engine.rebuildNow();
        CHECK (isNear (play (0.5), perSecond * 2.5, perSecond * 0.02));
    }
    SECTION ("through many keys without a jump")
    {
        float last = before;
        for (int key = 61; key < 73; ++key)
        {
            note.setKey (key, nullptr);
            engine.rebuildNow();
            const float value = play (0.03);
            CHECK (value > last);
            CHECK (value - last < perSecond * 0.07);
            last = value;
        }
        note.setLength (kPpq * 2, nullptr);
        engine.rebuildNow();
        play (1.0);
        CHECK (play (0.1) == 0.0f);
    }
}

TEST_CASE ("Changing the speed of a pattern clip also changes the speed of its samples", "[engine][sampler][audioclips]")
{
    const SoundFile file (kRate, 8.0, ramp);
    registerCoreBuiltins();
    registerInstrumentBuiltins();
    const std::unique_ptr<Project> project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    Channel channel = project->addChannel ("Sound", makeBuiltinProcessorType (Sampler::kTypeId), nullptr);
    channel.setProcessorState (Sampler::createState (juce::File (file.getPath()), false), nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.setLengthTicks (kPpq * 8, nullptr);
    NoteList list = pattern.getNoteList (channel.getId(), true, nullptr);
    list.addNote (0, kPpq * 8, 60, 1.0f, nullptr);
    Clip clip = project->addClip ("pattern", pattern.getId(), 0, 0, kPpq * 8, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, (double) kRate, 512});
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    const auto play = [&] (double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (kRate * seconds));
        engine.renderOffline (audio);
        return (double) audio.getSample (0, audio.getNumSamples() - 1);
    };
    const double perSecond = play (1.0);
    REQUIRE (perSecond > 0.01);

    SECTION ("from the start")
    {
        clip.setSpeed (0.5, nullptr);
        clip.setLength (kPpq * 16, nullptr);
        engine.rebuildNow();
        engine.setPositionTicks (0);
        CHECK (isNear (play (2.0), perSecond, perSecond * 0.02));
        CHECK (isNear (play (4.0), perSecond * 3.0, perSecond * 0.02));
    }
    SECTION ("while it plays")
    {
        clip.setSpeed (2.0, nullptr);
        clip.setLength (kPpq * 4, nullptr);
        engine.rebuildNow();
        CHECK (isNear (play (0.5), perSecond * 3.0, perSecond * 0.02));
        clip.setSpeed (1.0, nullptr);
        clip.setLength (kPpq * 8, nullptr);
        engine.rebuildNow();
        CHECK (isNear (play (0.5), perSecond * 2.0, perSecond * 0.02));
    }
}

namespace
{
struct PatternFixture
{
    explicit PatternFixture (const juce::String& path, juce::int64 length = kPpq * 8)
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        project = Project::createDefault();
        project->setBpm (120.0, nullptr);
        Channel channel = project->addChannel ("Sound", makeBuiltinProcessorType (Sampler::kTypeId), nullptr);
        channel.setProcessorState (Sampler::createState (juce::File (path), false), nullptr);
        Pattern pattern = project->getCurrentPattern();
        pattern.setLengthTicks (length, nullptr);
        pattern.getNoteList (channel.getId(), true, nullptr).addNote (0, length, 60, 1.0f, nullptr);
        clip = project->addClip ("pattern", pattern.getId(), 0, 0, length, nullptr);
        engine = std::make_unique<Engine> (project->getState(), project->getUndoManager(), EngineOptions{false, (double) kRate, 512});
        engine->setPlayMode (PlayMode::Song);
    }

    juce::AudioBuffer<float> render (double seconds)
    {
        juce::AudioBuffer<float> audio (2, (int) (kRate * seconds));
        engine->renderOffline (audio);
        return audio;
    }

    double getLast (double seconds)
    {
        const juce::AudioBuffer<float> audio = render (seconds);
        return (double) audio.getSample (0, audio.getNumSamples() - 1);
    }

    std::unique_ptr<Project> project;
    Clip clip;
    std::unique_ptr<Engine> engine;
};
} // namespace

TEST_CASE ("The stretch modes of a pattern clip apply to its samples", "[engine][sampler][audioclips]")
{
    const SoundFile file (44100.0, 4.0, sine (440.0));
    PatternFixture song (file.getPath());
    const auto play = [&song] (const char* mode, float pitch)
    {
        song.clip.setSpeed (0.5, nullptr);
        song.clip.setLength (kPpq * 16, nullptr);
        song.clip.setStretchMode (mode, nullptr);
        song.clip.setPitchSemis (pitch, nullptr);
        song.engine->rebuildNow();
        song.engine->play();
        return song.render (7.0);
    };

    SECTION ("resample")
    {
        const juce::AudioBuffer<float> audio = play ("resample", 0.0f);
        CHECK (isNear (measureFrequency (audio, 1.0, 3.0), 220.0, 2.0));
        CHECK (audio.getRMSLevel (0, kRate * 6, kRate / 2) > 0.1f);
    }
    SECTION ("the stretch modes keep the pitch and fill the longer clip")
    {
        for (const char* mode : {"stretch", "transient", "speech"})
        {
            song.engine->stop();
            const juce::AudioBuffer<float> audio = play (mode, 0.0f);
            CHECK (isNear (measureFrequency (audio, 1.0, 3.0), 440.0, 4.0));
            CHECK (audio.getRMSLevel (0, kRate * 6, kRate / 2) > 0.1f);
        }
    }
    SECTION ("stretched an octave higher") { CHECK (isNear (measureFrequency (play ("stretch", 12.0f), 1.0, 3.0), 880.0, 6.0)); }
    SECTION ("notes only leaves the sample alone")
    {
        const juce::AudioBuffer<float> audio = play ("notes", 0.0f);
        CHECK (isNear (measureFrequency (audio, 1.0, 3.0), 440.0, 2.0));
        CHECK (audio.getMagnitude (0, kRate * 5, kRate) < 0.001f);
    }
}

TEST_CASE ("The pitch of a stretched pattern transposes other instruments", "[sequence][audioclips]")
{
    const std::unique_ptr<Project> project = Project::createDefault();
    const Channel channel = project->addChannel ("Tone", "builtin:testtone", nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.getNoteList (channel.getId(), true, nullptr).addNote (0, kPpq, 60, 1.0f, nullptr);
    Clip clip = project->addClip ("pattern", pattern.getId(), 0, 0, kPpq * 2, nullptr);
    clip.setStretchMode ("stretch", nullptr);
    clip.setPitchSemis (3.0f, nullptr);
    const CompiledSequence sequence = compileSong (*project, {{channel.getId(), {0, 0}}}, 0.0f);
    REQUIRE (sequence.events.size() == 2);
    CHECK (sequence.events[0].key == 63);
    CHECK (sequence.events[1].key == 63);
    CHECK_FALSE (sequence.events[0].stretch.isChanged());
}

TEST_CASE ("A pattern continues in the right place when its track is unmuted", "[engine][sampler]")
{
    const SoundFile file (kRate, 8.0, ramp);
    PatternFixture song (file.getPath());
    Track track = song.project->getTracks().front();
    song.engine->play();
    const double perSecond = song.getLast (1.0);
    REQUIRE (perSecond > 0.01);

    track.setMuted (true, nullptr);
    song.engine->rebuildNow();
    CHECK (isNear (song.getLast (0.5), 0.0, 1.0e-6));
    track.setMuted (false, nullptr);
    song.engine->rebuildNow();
    CHECK (isNear (song.getLast (0.5), perSecond * 2.0, perSecond * 0.02));

    song.clip.setMuted (true, nullptr);
    song.engine->rebuildNow();
    song.render (0.5);
    song.clip.setMuted (false, nullptr);
    song.engine->rebuildNow();
    CHECK (isNear (song.getLast (0.5), perSecond * 3.0, perSecond * 0.02));
}

TEST_CASE ("Samples in patterns follow the playhead", "[engine][sampler]")
{
    const SoundFile file (kRate, 8.0, ramp);
    PatternFixture song (file.getPath());
    song.engine->play();
    const double perSecond = song.getLast (1.0);
    song.engine->setPositionTicks (kPpq * 5);
    CHECK (isNear (song.getLast (0.5), perSecond * 3.0, perSecond * 0.02));
    song.engine->stop();
    song.engine->setPositionTicks (kPpq * 2);
    song.engine->play();
    CHECK (isNear (song.getLast (0.5), perSecond * 1.5, perSecond * 0.02));
}

TEST_CASE ("Audio clips fade in and out", "[engine][audioclips]")
{
    const SoundFile file (kRate, 4.0, [] (double) { return 0.5f; });
    ClipFixture song (file.getPath(), 0, kPpq * 4);
    song.clip.setFadeIn (kPpq, nullptr);
    song.clip.setFadeOut (kPpq * 2, nullptr);
    song.start();
    const juce::AudioBuffer<float> audio = song.render (2.5);
    CHECK (isNear (audio.getSample (0, kRate / 4), 0.25, 0.002));
    CHECK (isNear (audio.getSample (0, kRate * 3 / 4), 0.5, 0.002));
    CHECK (isNear (audio.getSample (0, kRate * 3 / 2), 0.25, 0.002));
    CHECK (isNear (audio.getSample (0, kRate * 7 / 4), 0.125, 0.002));
    CHECK (audio.getMagnitude (0, kRate * 2 + 1, kRate / 4) == 0.0f);
}

TEST_CASE ("Volume and fades of a pattern clip change the sound of its instruments", "[engine][audioclips]")
{
    const SoundFile file (kRate, 4.0, [] (double) { return 0.5f; });
    PatternFixture song (file.getPath(), kPpq * 4);
    song.engine->play();
    const double level = song.getLast (1.0);
    REQUIRE (level > 0.01);
    song.engine->stop();
    song.engine->setPositionTicks (0);

    SECTION ("volume")
    {
        song.clip.setGainDb (-6.0206f, nullptr);
        song.engine->rebuildNow();
        song.engine->play();
        CHECK (isNear (song.getLast (1.0), level * 0.5, level * 0.01));
        song.clip.setGainDb (0.0f, nullptr);
        song.engine->rebuildNow();
        CHECK (isNear (song.getLast (0.1), level, level * 0.01));
    }
    SECTION ("fades")
    {
        song.clip.setFadeIn (kPpq, nullptr);
        song.clip.setFadeOut (kPpq * 2, nullptr);
        song.engine->rebuildNow();
        song.render (0.2);
        song.engine->play();
        const juce::AudioBuffer<float> audio = song.render (1.9);
        CHECK (std::abs (audio.getMagnitude (0, 0, 64)) < (float) (level * 0.02));
        CHECK (isNear (audio.getSample (0, kRate / 4), level * 0.5, level * 0.02));
        CHECK (isNear (audio.getSample (0, kRate * 3 / 4), level, level * 0.02));
        CHECK (isNear (audio.getSample (0, kRate * 3 / 2), level * 0.5, level * 0.02));
    }
    SECTION ("a following clip without changes is at full volume")
    {
        song.clip.setGainDb (-40.0f, nullptr);
        song.project->addClip ("pattern", song.clip.getRefId(), 1, kPpq * 4, kPpq * 4, nullptr);
        song.engine->rebuildNow();
        song.engine->play();
        CHECK (song.getLast (1.0) < level * 0.02);
        CHECK (isNear (song.getLast (1.5), level, level * 0.02));
    }
}

TEST_CASE ("Levels of pattern clips are compiled for the channels they play", "[sequence][audioclips]")
{
    const std::unique_ptr<Project> project = Project::createDefault();
    const Channel played = project->addChannel ("Played", "builtin:testtone", nullptr);
    const Channel silent = project->addChannel ("Silent", "builtin:testtone", nullptr);
    Pattern pattern = project->getCurrentPattern();
    pattern.getNoteList (played.getId(), true, nullptr).addNote (0, kPpq, 60, 1.0f, nullptr);
    Clip clip = project->addClip ("pattern", pattern.getId(), 0, kPpq, kPpq * 4, nullptr);
    const ChannelPlayMap channels{{played.getId(), {0, 0}}, {silent.getId(), {1, 0}}};
    CHECK (compileClipLevels (*project, channels).empty());

    clip.setFadeIn (kPpq * 2, nullptr);
    const std::map<int, std::vector<ClipLevel>> levels = compileClipLevels (*project, channels);
    REQUIRE (levels.size() == 1);
    REQUIRE (levels.at (0).size() == 1);
    const ClipLevel level = levels.at (0).front();
    CHECK_FALSE (level.isActive (0.0));
    CHECK (isNear (level.levelAt (kPpq * 2.0), 0.5, 1.0e-6));
    CHECK (isNear (level.levelAt (kPpq * 4.0), 1.0, 1.0e-6));

    clip.setMuted (true, nullptr);
    CHECK (compileClipLevels (*project, channels).empty());
}
