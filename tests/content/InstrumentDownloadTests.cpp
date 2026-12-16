#include "../instruments/TestSoundFont.h"
#include "content/InstrumentDownload.h"
#include "content/StarterKit.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
void addFile (juce::OutputStream& stream, const juce::String& name, const juce::MemoryBlock& content)
{
    juce::MemoryBlock header (512, true);
    header.copyFrom (name.toRawUTF8(), 0, name.getNumBytesAsUTF8());
    juce::String octal;
    for (size_t left = content.getSize(); left > 0; left /= 8)
    {
        octal = juce::String (static_cast<int> (left % 8)) + octal;
    }
    octal = octal.paddedLeft ('0', 11);
    header.copyFrom (octal.toRawUTF8(), 124, 11);
    stream << header << content;
    stream.writeRepeatedByte (0, (512 - content.getSize() % 512) % 512);
}

struct DownloadFixture
{
    DownloadFixture()
    {
        folder.getFile().createDirectory();
        SoundLibrary::getInstance().getFile().loadFileAsData (sounds);
        {
            juce::FileOutputStream file (archive);
            juce::GZIPCompressorOutputStream stream (file, 6, juce::GZIPCompressorOutputStream::windowBitsGZIP);
            addFile (stream, "pack/README", juce::MemoryBlock ("hello", 5));
            addFile (stream, "pack/" + SoundLibrary::kFileName, sounds);
            addFile (stream, "pack/COPYING", juce::MemoryBlock ("free", 4));
            stream.writeRepeatedByte (0, 1024);
        }
        package = {juce::URL (archive).toString (false), juce::SHA256 (archive).toHexString(), archive.getSize()};
    }

    ~DownloadFixture() { folder.getFile().deleteRecursively(); }

    InstrumentDownload::State download()
    {
        InstrumentDownload job (package, target);
        job.start();
        REQUIRE (job.waitUntilDone (20000));
        return job.getState();
    }

    const TestSoundFont font;
    juce::TemporaryFile folder;
    juce::File archive = folder.getFile().getChildFile ("pack.tar.gz");
    juce::File target = folder.getFile().getChildFile ("Instruments");
    juce::MemoryBlock sounds;
    ContentPackage package;
};
} // namespace

TEST_CASE ("The instrument sounds are listed in the manifest", "[content]")
{
    const ContentPackage package = findContentPackage ("fluidr3-gm");
    CHECK (package.url.startsWith ("https://"));
    CHECK (package.sha256.length() == 64);
    CHECK (package.size > 100000000);
    CHECK (findContentPackage ("nothing").url.isEmpty());
}

TEST_CASE ("Downloaded sounds are checked and unpacked", "[content]")
{
    DownloadFixture fixture;
    CHECK (fixture.download() == InstrumentDownload::State::Finished);
    juce::MemoryBlock unpacked;
    REQUIRE (fixture.target.getChildFile (SoundLibrary::kFileName).loadFileAsData (unpacked));
    CHECK (unpacked == fixture.sounds);
    CHECK (fixture.target.getChildFile ("FluidR3_GM-LICENSE.txt").loadFileAsString() == "free");
    CHECK (fixture.target.getNumberOfChildFiles (juce::File::findFiles) == 2);
}

TEST_CASE ("Broken downloads leave nothing behind", "[content]")
{
    DownloadFixture fixture;
    SECTION ("wrong content")
    {
        fixture.package.sha256 = juce::String::repeatedString ("0", 64);
        CHECK (fixture.download() == InstrumentDownload::State::Damaged);
    }
    SECTION ("cut off")
    {
        fixture.package.size += 100;
        CHECK (fixture.download() == InstrumentDownload::State::NoConnection);
    }
    SECTION ("missing")
    {
        fixture.archive.deleteFile();
        CHECK (fixture.download() == InstrumentDownload::State::NoConnection);
    }
    CHECK (fixture.target.getNumberOfChildFiles (juce::File::findFiles) == 0);
}

TEST_CASE ("The starter kit is balanced and keeps changed files", "[content]")
{
    const juce::TemporaryFile folder;
    REQUIRE (createStarterKit (folder.getFile()));
    const juce::File cowbell = folder.getFile().getChildFile ("Cowbell.wav");
    const juce::File kick = folder.getFile().getChildFile ("Kick.wav");
    const std::unique_ptr<juce::AudioFormatReader> reader (
        juce::WavAudioFormat().createReaderFor (cowbell.createInputStream().release(), true));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> audio (1, static_cast<int> (reader->lengthInSamples));
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, false);
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) < 0.35f);

    juce::MemoryBlock original;
    REQUIRE (cowbell.loadFileAsData (original));
    kick.replaceWithText ("my own kick");
    REQUIRE (createStarterKit (folder.getFile()));
    juce::MemoryBlock second;
    REQUIRE (cowbell.loadFileAsData (second));
    CHECK (second == original);
    CHECK (kick.loadFileAsString() == "my own kick");
    folder.getFile().deleteRecursively();
}
