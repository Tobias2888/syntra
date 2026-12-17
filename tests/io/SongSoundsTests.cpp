#include "engine/BuiltinProcessor.h"
#include "instruments/Sampler.h"
#include "io/ProjectFile.h"

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

using namespace syntra;

namespace
{
struct SoundFixture
{
    SoundFixture()
    {
        folder.createDirectory();
        useComputer ("first");
        clipSound.replaceWithText ("sound of the clip");
        samplerSound.replaceWithText ("sound of the sampler");
        const AudioFile file = project->addAudioFile (clipSound.getFullPathName(), nullptr);
        project->addClip ("audio", file.getId(), 0, 0, 960, nullptr);
        Channel channel = project->addChannel ("Sampler", makeBuiltinProcessorType (Sampler::kTypeId), nullptr);
        channel.setProcessorState (createState (samplerSound), nullptr);
    }
    ~SoundFixture()
    {
        io::setSoundFolder (previousFolder);
        folder.deleteRecursively();
    }

    void useComputer (const juce::String& name) const { io::setSoundFolder (folder.getChildFile (name)); }

    static juce::String createState (const juce::File& file)
    {
        juce::XmlElement state ("STATE");
        state.createNewChildElement ("EXTRA")->setAttribute ("file", file.getFullPathName());
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (state, block);
        return block.toBase64Encoding();
    }

    std::unique_ptr<Project> load (const io::SoundFinder& findMoved = {}) const
    {
        juce::String error;
        std::unique_ptr<Project> loaded = io::loadProject (song, error, findMoved);
        REQUIRE (loaded != nullptr);
        return loaded;
    }

    static juce::StringArray readSounds (const Project& loaded)
    {
        juce::StringArray texts;
        for (const juce::String& path : io::findSoundPaths (loaded))
        {
            texts.add (juce::File (path).loadFileAsString());
        }
        return texts;
    }

    juce::File previousFolder = io::getSoundFolder();
    juce::File folder =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-sounds-" + juce::Uuid().toString());
    juce::File clipSound = folder.getChildFile ("Clip.wav");
    juce::File samplerSound = folder.getChildFile ("Größe.wav");
    juce::File song = folder.getChildFile ("song.snt");
    std::unique_ptr<Project> project = Project::createDefault();
};

const juce::StringArray kBothSounds{"sound of the clip", "sound of the sampler"};
} // namespace

TEST_CASE ("A song brings its sounds to another computer", "[io][sounds]")
{
    const SoundFixture fixture;
    const juce::String before = fixture.project->toXmlString();
    REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk());
    CHECK (fixture.project->toXmlString() == before);

    CHECK (fixture.load()->toXmlString() == before);

    fixture.clipSound.deleteFile();
    fixture.samplerSound.deleteFile();
    fixture.useComputer ("second");
    const std::unique_ptr<Project> moved = fixture.load();
    CHECK (SoundFixture::readSounds (*moved) == kBothSounds);
    for (const juce::String& path : io::findSoundPaths (*moved))
    {
        CHECK (juce::File (path).isAChildOf (fixture.folder.getChildFile ("second")));
    }

    REQUIRE (io::saveProject (*moved, fixture.song).wasOk());
    fixture.useComputer ("third");
    CHECK (SoundFixture::readSounds (*fixture.load()) == kBothSounds);
}

TEST_CASE ("A different sound at the same place does not replace the song's sound", "[io][sounds]")
{
    const SoundFixture fixture;
    REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk());
    fixture.clipSound.replaceWithText ("edited");
    CHECK (SoundFixture::readSounds (*fixture.load()).contains ("edited"));

    fixture.useComputer ("second");
    CHECK (SoundFixture::readSounds (*fixture.load()) == kBothSounds);
}

TEST_CASE ("Saving keeps sounds whose files have disappeared", "[io][sounds]")
{
    const SoundFixture fixture;
    REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk());
    fixture.clipSound.deleteFile();
    fixture.samplerSound.deleteFile();

    SECTION ("with sounds in the song") { REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk()); }
    SECTION ("with links only")
    {
        REQUIRE (io::saveProject (*fixture.project, fixture.song, nullptr, io::SoundStorage::LinksOnly).wasOk());
    }
    CHECK (SoundFixture::readSounds (*fixture.load()) == kBothSounds);
}

TEST_CASE ("Links only and unused sounds stay out of the song", "[io][sounds]")
{
    const SoundFixture fixture;
    const juce::File unused = fixture.folder.getChildFile ("Unused.wav");
    unused.replaceWithText ("unused");
    fixture.project->addAudioFile (unused.getFullPathName(), nullptr);
    REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk());
    CHECK (juce::ZipFile (fixture.song).getNumEntries() == 4);

    REQUIRE (io::saveProject (*fixture.project, fixture.song, nullptr, io::SoundStorage::LinksOnly).wasOk());
    CHECK (juce::ZipFile (fixture.song).getNumEntries() == 1);
}

TEST_CASE ("A moved sound on the same computer is left to the search for moved sounds", "[io][sounds]")
{
    const SoundFixture fixture;
    REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk());
    const juce::File moved = fixture.folder.getChildFile ("Elsewhere.wav");
    REQUIRE (fixture.clipSound.moveFileTo (moved));
    const io::SoundFinder find = [moved] (const juce::File&) { return moved; };
    CHECK (io::findSoundPaths (*fixture.load (find)).contains (fixture.clipSound.getFullPathName()));
}

TEST_CASE ("Damaged sounds in a song are not unpacked", "[io][sounds]")
{
    const SoundFixture fixture;
    const juce::String xml = fixture.project->toXmlString();
    juce::XmlElement index ("SOUNDS");
    juce::XmlElement* sound = index.createNewChildElement ("SOUND");
    sound->setAttribute ("path", fixture.clipSound.getFullPathName());
    sound->setAttribute ("entry", "samples/1");
    SECTION ("wrong content") { sound->setAttribute ("hash", juce::String::repeatedString ("a", 32)); }
    SECTION ("a path as hash") { sound->setAttribute ("hash", "../../../../../../../../../../../../x"); }
    fixture.clipSound.deleteFile();
    juce::ZipFile::Builder zip;
    const juce::String indexText = index.toString();
    const juce::Time now = juce::Time::getCurrentTime();
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 9, "project.xml", now);
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (indexText.toRawUTF8(), indexText.getNumBytesAsUTF8(), true), 9,
                  "samples/index.xml", now);
    zip.addEntry (std::make_unique<juce::MemoryInputStream> ("evil", 4, true), 0, "samples/1", now);
    {
        juce::FileOutputStream out (fixture.song);
        REQUIRE (zip.writeToStream (out, nullptr));
    }
    fixture.useComputer ("second");
    CHECK (fixture.load()->toXmlString() == xml);
    CHECK (fixture.folder.getChildFile ("second").findChildFiles (juce::File::findFiles, true, "*.wav").isEmpty());
}

TEST_CASE ("The real sampler finds its sound after moving the song", "[io][sounds]")
{
    SoundFixture fixture;
    const juce::File wav = fixture.folder.getChildFile ("Tone.wav");
    {
        juce::AudioBuffer<float> buffer (1, 4800);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            buffer.setSample (0, i, std::sin (static_cast<float> (i) * 0.05f));
        }
        std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
        juce::WavAudioFormat format;
        const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()));
    }
    Sampler sampler;
    REQUIRE (sampler.loadFile (wav));
    fixture.project->getChannels().back().setProcessorState (encodeProcessorState (sampler), nullptr);
    REQUIRE (io::saveProject (*fixture.project, fixture.song).wasOk());
    wav.deleteFile();
    fixture.useComputer ("second");

    Sampler restored;
    restoreProcessorState (restored, fixture.load()->getChannels().back().getProcessorState());
    CHECK (restored.getFile().existsAsFile());
    CHECK (restored.getFile().getFileName() == "Tone.wav");
}
