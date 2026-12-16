#include "engine/ProcessorRegistry.h"
#include "io/ProjectFile.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
void writeFile (const juce::File& f, const juce::String& content)
{
    f.getParentDirectory().createDirectory();
    REQUIRE (f.replaceWithText (content));
}

/** The state a built-in sampler stores: EXTRA holds the sample path. */
juce::String samplerState (const juce::String& path)
{
    juce::ValueTree root ("SYNTRA_PROCESSOR");
    root.setProperty ("typeId", "sampler", nullptr);
    juce::ValueTree extra ("EXTRA");
    extra.setProperty ("file", path, nullptr);
    root.appendChild (extra, nullptr);
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (*root.createXml(), mb);
    return mb.toBase64Encoding();
}

juce::String samplerPath (const juce::String& state)
{
    juce::MemoryBlock mb;
    mb.fromBase64Encoding (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
    return xml != nullptr && xml->getChildByName ("EXTRA") != nullptr ? xml->getChildByName ("EXTRA")->getStringAttribute ("file")
                                                                      : juce::String();
}
} // namespace

TEST_CASE ("Collect & save puts the samples into the project file", "[io][collect]")
{
    registerCoreBuiltins();
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    const auto loop = root.getChildFile ("library/loops/drums.wav");
    const auto kick = root.getChildFile ("library/kicks/kick.wav");
    const auto otherKick = root.getChildFile ("other/kick.wav"); // same name, different file
    writeFile (loop, "LOOP");
    writeFile (kick, "KICK");
    writeFile (otherKick, "OTHER KICK");

    auto project = Project::createDefault();
    const auto loopId = project->addAudioFile (loop.getFullPathName(), nullptr).getId();
    project->addAudioFile (root.getChildFile ("gone/missing.wav").getFullPathName(), nullptr);
    project->addChannel ("Kick", "builtin:testtone", nullptr).setProcessorState (samplerState (kick.getFullPathName()), nullptr);
    project->addChannel ("Kick 2", "builtin:testtone", nullptr).setProcessorState (samplerState (otherKick.getFullPathName()), nullptr);

    const auto file = root.getChildFile ("songs/song.snt");
    io::SaveOptions options;
    options.collectSamples = true;
    io::SaveReport report;
    REQUIRE (io::saveProject (*project, file, nullptr, options, &report).wasOk());
    CHECK (report.collected.size() == 3);
    CHECK (report.missing.size() == 1);
    CHECK (report.missing[0].endsWith ("missing.wav"));
    CHECK (project->findAudioFile (loopId).getPath() == loop.getFullPathName()); // the open project is unchanged

    {
        juce::ZipFile zip (file);
        CHECK (zip.getEntry ("samples/drums.wav") != nullptr);
        CHECK (zip.getEntry ("samples/kick.wav") != nullptr);
        CHECK (zip.getEntry ("samples/kick (2).wav") != nullptr);
    }

    // on another computer: the original samples are gone
    root.getChildFile ("library").deleteRecursively();
    root.getChildFile ("other").deleteRecursively();
    io::getCollectedSamplesFolder (file).deleteRecursively();

    juce::String error;
    auto loaded = io::loadProject (file, error);
    REQUIRE (loaded != nullptr);
    const juce::File loadedLoop (loaded->findAudioFile (loopId).getPath());
    CHECK (loadedLoop.existsAsFile());
    CHECK (loadedLoop.loadFileAsString() == "LOOP");
    CHECK (loadedLoop.isAChildOf (io::getCollectedSamplesFolder (file)));
    auto channels = loaded->getChannels();
    REQUIRE (channels.size() == 2);
    CHECK (juce::File (samplerPath (channels[0].getProcessorState())).loadFileAsString() == "KICK");
    CHECK (juce::File (samplerPath (channels[1].getProcessorState())).loadFileAsString() == "OTHER KICK");
    CHECK_FALSE (loaded->getUndoManager().canUndo());

    // saving again (with collect) keeps the samples inside
    io::SaveReport again;
    REQUIRE (io::saveProject (*loaded, file, nullptr, options, &again).wasOk());
    CHECK (again.collected.size() == 3);
    io::getCollectedSamplesFolder (file).deleteRecursively();
}

TEST_CASE ("A moved project finds its samples next to it", "[io][collect]")
{
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    auto project = Project::createDefault();
    const auto id = project->addAudioFile ("/old/computer/Music/vocals.wav", nullptr).getId();
    const auto file = root.getChildFile ("moved/song.snt");
    REQUIRE (io::saveProject (*project, file).wasOk());

    writeFile (root.getChildFile ("moved/samples/vocals.wav"), "VOCALS");
    juce::String error;
    auto loaded = io::loadProject (file, error);
    REQUIRE (loaded != nullptr);
    CHECK (juce::File (loaded->findAudioFile (id).getPath()).loadFileAsString() == "VOCALS");
}

TEST_CASE ("Collected samples cannot be unpacked outside their folder", "[io][collect]")
{
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    root.createDirectory();
    const auto file = root.getChildFile ("evil.snt");
    {
        auto project = Project::createDefault();
        const auto xml = project->toXmlString();
        juce::FileOutputStream out (file);
        juce::ZipFile::Builder zip;
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 9, "project.xml",
                      juce::Time::getCurrentTime());
        zip.addEntry (std::make_unique<juce::MemoryInputStream> ("x", 1, true), 0, "samples/../../escaped.txt",
                      juce::Time::getCurrentTime());
        REQUIRE (zip.writeToStream (out, nullptr));
    }
    juce::String error;
    REQUIRE (io::loadProject (file, error) != nullptr);
    CHECK_FALSE (io::getCollectedSamplesFolder (file).getParentDirectory().getChildFile ("escaped.txt").existsAsFile());
    CHECK_FALSE (
        io::getCollectedSamplesFolder (file).getParentDirectory().getParentDirectory().getChildFile ("escaped.txt").existsAsFile());
    io::getCollectedSamplesFolder (file).deleteRecursively();
}
