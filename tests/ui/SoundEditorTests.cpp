#include "engine/ProcessorRegistry.h"
#include "instruments/Instruments.h"
#include "instruments/Sampler.h"
#include "ui/DemoProject.h"
#include "ui/SoundEditor.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

using namespace syntra;

namespace
{
constexpr double kRate = 44100.0;

juce::AudioBuffer<float> createRamp (int length)
{
    juce::AudioBuffer<float> audio (1, length);
    for (int i = 0; i < length; ++i)
    {
        audio.setSample (0, i, static_cast<float> (i) / static_cast<float> (length));
    }
    return audio;
}

juce::AudioBuffer<float> createTone (int length, float level, float noiseLevel, juce::Range<int> toneRange)
{
    std::mt19937 random (7);
    std::uniform_real_distribution<float> noise (-noiseLevel, noiseLevel);
    juce::AudioBuffer<float> audio (2, length);
    for (int i = 0; i < length; ++i)
    {
        const float phase = static_cast<float> (i) * juce::MathConstants<float>::twoPi * 440.0f / static_cast<float> (kRate);
        const float tone = toneRange.contains (i) ? level * std::sin (phase) : 0.0f;
        audio.setSample (0, i, tone + noise (random));
        audio.setSample (1, i, tone + noise (random));
    }
    return audio;
}

SoundDocument createDocument (juce::AudioBuffer<float> audio)
{
    SoundDocument document;
    document.set (std::move (audio), kRate);
    return document;
}

struct SoundFixture
{
    SoundFixture()
    {
        registerInstrumentBuiltins();
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        folder.getFile().createDirectory();
        context.findRecordingFolder = [this] { return folder.getFile().getChildFile ("Recordings"); };
        REQUIRE (saveSound (createTone (44100, 0.5f, 0.0f, {0, 44100}), kRate, sound).wasOk());
        project->setBpm (120.0, nullptr);
    }
    ~SoundFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        folder.getFile().deleteRecursively();
    }

    Clip addClip (juce::int64 start, juce::int64 offset, juce::int64 length)
    {
        Clip clip = project->addClip ("audio", project->addAudioFile (sound.getFullPathName(), nullptr).getId(), 0, start, length, nullptr);
        clip.setOffset (offset, nullptr);
        return clip;
    }

    juce::File getSound (const Clip& clip) const { return juce::File (project->findAudioFile (clip.getRefId()).getPath()); }

    SyntraLookAndFeel lookAndFeel;
    juce::TemporaryFile folder;
    juce::File sound = folder.getFile().getChildFile ("Voice.wav");
    std::unique_ptr<Project> project = createEmptyProject();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    UiContext context{*project, *engine};
};
} // namespace

TEST_CASE ("Sound edits change exactly the chosen part", "[ui][sound]")
{
    SoundDocument document = createDocument (createRamp (10000));

    document.remove ({4000, 6000});
    CHECK (document.getLength() == 8000);
    CHECK (std::abs (document.getAudio().getSample (0, 3000) - 0.3f) < 1.0e-5f);
    CHECK (std::abs (document.getAudio().getSample (0, 5000) - 0.7f) < 1.0e-5f);

    document.undo();
    document.keep ({4000, 6000});
    CHECK (document.getLength() == 2000);
    CHECK (std::abs (document.getAudio().getSample (0, 0) - 0.4f) < 1.0e-5f);

    document.undo();
    document.silence ({4000, 6000});
    CHECK (document.getLength() == 10000);
    CHECK (document.getAudio().getSample (0, 5000) == 0.0f);
    CHECK (std::abs (document.getAudio().getSample (0, 3999) - 0.3999f) < 1.0e-5f);
    CHECK (std::abs (document.getAudio().getSample (0, 6000) - 0.6f) < 1.0e-5f);

    document.undo();
    document.reverse ({4000, 6000});
    CHECK (std::abs (document.getAudio().getSample (0, 4000) - 0.5999f) < 1.0e-5f);

    document.undo();
    document.fade ({4000, 6000}, true);
    CHECK (document.getAudio().getSample (0, 4000) == 0.0f);
    CHECK (std::abs (document.getAudio().getSample (0, 6000) - 0.6f) < 1.0e-5f);

    document.undo();
    document.insert (4000, createRamp (500), kRate / 2.0);
    CHECK (document.getLength() == 11000);
    CHECK (std::abs (document.getAudio().getSample (0, 5000) - 0.4f) < 1.0e-5f);

    document.undo();
    document.changeVolume ({0, 10000}, 0.25f);
    document.maximise ({0, 10000});
    CHECK (std::abs (getPeak (document.getAudio(), {0, 10000}) - 0.97f) < 1.0e-4f);
}

TEST_CASE ("A sound can not be emptied completely", "[ui][sound]")
{
    SoundDocument document = createDocument (createRamp (1000));
    document.remove ({0, 1000});
    document.remove ({400, 400});
    CHECK (document.getLength() == 1000);
    CHECK_FALSE (document.hasChanges());
}

TEST_CASE ("Sound edits can be undone step by step", "[ui][sound]")
{
    SoundDocument document = createDocument (createRamp (1000));
    document.remove ({0, 100});
    document.remove ({0, 100});
    CHECK (document.hasChanges());
    document.undo();
    CHECK (document.getLength() == 900);
    document.undo();
    CHECK (document.getLength() == 1000);
    CHECK_FALSE (document.hasChanges());
    CHECK_FALSE (document.canUndo());
    document.redo();
    CHECK (document.getLength() == 900);
    document.silence ({0, 10});
    CHECK_FALSE (document.canRedo());
}

TEST_CASE ("Positions follow cuts and insertions", "[ui][sound]")
{
    SoundDocument document = createDocument (createRamp (1000));
    document.remove ({100, 200});
    CHECK (document.mapStart (50) == 50);
    CHECK (document.mapStart (150) == 100);
    CHECK (document.mapEnd (150) == 100);
    CHECK (document.mapStart (500) == 400);
    CHECK (document.mapEnd (1000) == 900);
    document.insert (0, createRamp (30), kRate);
    CHECK (document.mapStart (0) == 0);
    CHECK (document.mapEnd (1000) == 930);
    document.undo();
    CHECK (document.mapEnd (1000) == 900);
}

TEST_CASE ("Silence at the edges is trimmed", "[ui][sound]")
{
    SoundDocument document = createDocument (createTone (44100, 0.5f, 0.0f, {10000, 20000}));
    REQUIRE (document.trimSilence());
    CHECK (document.getLength() >= 9900);
    CHECK (document.getLength() < 11200);
    SoundDocument silent = createDocument (createTone (4410, 0.0f, 0.0f, {}));
    CHECK_FALSE (silent.trimSilence());
}

TEST_CASE ("Noise removal lowers the noise and keeps the tone", "[ui][sound]")
{
    const int length = 88200;
    const juce::Range<int> tone (33000, 66000);
    const juce::AudioBuffer<float> before = createTone (length, 0.4f, 0.02f, tone);
    const std::array<std::optional<SampleRange>, 2> profiles{std::nullopt, SampleRange (0, 30000)};
    for (const std::optional<SampleRange>& profile : profiles)
    {
        juce::AudioBuffer<float> audio (before);
        removeNoise (audio, kRate, {0.6f, profile, false});
        REQUIRE (audio.getNumSamples() == length);
        CHECK (audio.getRMSLevel (0, 5000, 20000) < before.getRMSLevel (0, 5000, 20000) * 0.25f);
        CHECK (std::abs (audio.getRMSLevel (0, 40000, 20000) / before.getRMSLevel (0, 40000, 20000) - 1.0f) < 0.05f);
    }

    juce::AudioBuffer<float> audio (before);
    removeNoise (audio, kRate, {0.6f, std::nullopt, true});
    CHECK (audio.getMagnitude (5000, 20000) == 0.0f);
    CHECK (audio.getRMSLevel (0, 40000, 20000) > 0.25f);
}

TEST_CASE ("Noise removal without strength keeps the sound", "[ui][sound]")
{
    const juce::AudioBuffer<float> before = createTone (20000, 0.4f, 0.0f, {0, 20000});
    for (const int length : {1, 100, 20000})
    {
        juce::AudioBuffer<float> audio = copyPart (before, {0, length});
        removeNoise (audio, kRate, {0.0f, std::nullopt, false});
        float difference = 0.0f;
        for (int i = 0; i < length; ++i)
        {
            difference = juce::jmax (difference, std::abs (audio.getSample (0, i) - before.getSample (0, i)));
        }
        CHECK (difference < 1.0e-3f);
    }
}

TEST_CASE ("An edited clip keeps playing the same spot and the original file stays", "[ui][sound]")
{
    SoundFixture ui;
    const juce::int64 original = ui.sound.getSize();
    const Clip clip = ui.addClip (0, 960, 960);
    const Clip other = ui.addClip (3840, 0, 1920);
    const juce::String previous = clip.getRefId();
    SoundEditor editor (ui.context, {SoundTarget::Kind::Clip, clip.getId()});
    REQUIRE (editor.open().wasOk());
    editor.getView().setSelection ({0, 11025});
    editor.use (SoundEditor::Tool::CutOut);
    REQUIRE (editor.apply().wasOk());

    CHECK (clip.getRefId() != previous);
    CHECK (other.getRefId() == previous);
    CHECK (clip.getStart() == 0);
    CHECK (std::abs (clip.getOffset() - 480) <= 1);
    CHECK (std::abs (clip.getLength() - 960) <= 1);
    CHECK (ui.getSound (clip).getParentDirectory().getFileName() == "Recordings");
    CHECK (ui.getSound (clip).existsAsFile());
    CHECK (ui.sound.getSize() == original);

    ui.project->getUndoManager().undo();
    CHECK (clip.getRefId() == previous);
    CHECK (clip.getOffset() == 960);
    CHECK (clip.getLength() == 960);
}

TEST_CASE ("An edited sound can replace the sound of all clips", "[ui][sound]")
{
    SoundFixture ui;
    const Clip clip = ui.addClip (0, 0, 1920);
    const Clip gone = ui.addClip (3840, 0, 480);
    const Clip kept = ui.addClip (7680, 960, 960);
    SoundDocument document;
    REQUIRE (document.load (ui.sound).wasOk());
    document.remove ({0, 22050});
    const SoundTarget target{SoundTarget::Kind::Clip, clip.getId()};
    CHECK (countOtherClips (*ui.project, target) == 2);
    REQUIRE (replaceSound (ui.context, target, document, true).wasOk());

    CHECK (ui.project->getClips().size() == 2);
    CHECK (kept.getRefId() == clip.getRefId());
    CHECK (std::abs (kept.getOffset()) <= 1);
    CHECK (std::abs (kept.getLength() - 960) <= 1);
    CHECK (std::abs (clip.getLength() - 960) <= 1);
    ui.project->getUndoManager().undo();
    CHECK (ui.project->getClips().size() == 3);
}

TEST_CASE ("The sound of a sampler channel can be edited", "[ui][sound]")
{
    SoundFixture ui;
    Sampler sampler;
    REQUIRE (sampler.loadFile (ui.sound));
    Channel channel = ui.project->addChannel ("Voice", makeBuiltinProcessorType (Sampler::kTypeId), nullptr);
    channel.setProcessorState (encodeProcessorState (sampler), nullptr);
    CHECK (hasEditableSound (channel));
    const SoundTarget target{SoundTarget::Kind::Channel, channel.getId()};
    CHECK (findSoundFile (ui.context, target) == ui.sound);

    SoundDocument document;
    REQUIRE (document.load (ui.sound).wasOk());
    document.reverse ({0, document.getLength()});
    REQUIRE (replaceSound (ui.context, target, document, false).wasOk());
    CHECK (findSoundFile (ui.context, target).getFileNameWithoutExtension().startsWith ("Voice"));
    CHECK (findSoundFile (ui.context, target) != ui.sound);
    ui.project->getUndoManager().undo();
    CHECK (findSoundFile (ui.context, target) == ui.sound);
}

TEST_CASE ("The sound editor reports unreadable sounds and missing clips", "[ui][sound]")
{
    SoundFixture ui;
    const juce::File broken = ui.folder.getFile().getChildFile ("broken.wav");
    broken.replaceWithText ("no sound");
    CHECK (SoundEditor (ui.context, {SoundTarget::Kind::File, broken.getFullPathName()}).open().failed());
    CHECK (SoundEditor (ui.context, {SoundTarget::Kind::Clip, "missing"}).open().failed());

    Clip clip = ui.addClip (0, 0, 1920);
    SoundDocument document;
    REQUIRE (document.load (ui.sound).wasOk());
    const SoundTarget target{SoundTarget::Kind::Clip, clip.getId()};
    ui.project->removeClip (clip.getId(), nullptr);
    CHECK (replaceSound (ui.context, target, document, false).failed());
}

TEST_CASE ("The sound editor works with the keyboard", "[ui][sound]")
{
    SoundFixture ui;
    SoundEditor editor (ui.context, {SoundTarget::Kind::File, ui.sound.getFullPathName()});
    REQUIRE (editor.open().wasOk());
    const auto press = [&editor] (int key, int mods = 0) { return editor.keyPressed (juce::KeyPress (key, mods, 0)); };
    const int ctrl = juce::ModifierKeys::commandModifier;
    SoundDocument& document = editor.getDocument();

    CHECK (press (juce::KeyPress::deleteKey));
    CHECK (document.getLength() == 44100);
    editor.getView().setSelection ({1000, 2000});
    CHECK (press ('X', ctrl));
    CHECK (document.getLength() == 43100);
    CHECK (press ('V', ctrl));
    CHECK (document.getLength() == 44100);
    CHECK (editor.getView().getSelection() == SampleRange (1000, 2000));
    CHECK (press (juce::KeyPress::deleteKey));
    CHECK (document.getLength() == 43100);
    CHECK (press ('Z', ctrl));
    CHECK (document.getLength() == 44100);
    CHECK (press ('Y', ctrl));
    CHECK (document.getLength() == 43100);
    CHECK (press ('A', ctrl));
    CHECK (editor.getView().getSelection().getLength() == 43100);
    for (const int letter : {'A', 'C', 'S', 'V', 'X', 'Z'})
    {
        CHECK_FALSE (press (letter));
    }
    bool isClosed = false;
    editor.onClose = [&isClosed] { isClosed = true; };
    while (document.canUndo())
    {
        press ('Z', ctrl);
    }
    editor.getView().setSelection ({10, 20});
    CHECK (press (juce::KeyPress::escapeKey));
    CHECK_FALSE (isClosed);
    CHECK (press (juce::KeyPress::escapeKey));
    CHECK (isClosed);
}

TEST_CASE ("Every tool of the sound editor fits into the smallest window", "[ui][sound]")
{
    SoundFixture ui;
    const Clip clip = ui.addClip (0, 480, 960);
    ui.addClip (3840, 0, 480);
    SoundEditor editor (ui.context, {SoundTarget::Kind::Clip, clip.getId()});
    REQUIRE (editor.open().wasOk());
    for (const int width : {640, 980})
    {
        editor.setSize (width, 380);
        for (juce::Component* child : editor.getChildren())
        {
            if (child->isVisible() && dynamic_cast<juce::Button*> (child) != nullptr)
            {
                CHECK (editor.getLocalBounds().contains (child->getBounds()));
                CHECK_FALSE (child->getBounds().intersects (editor.getView().getBounds()));
            }
        }
    }
}
