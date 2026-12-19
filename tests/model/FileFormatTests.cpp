#include "content/SoundPack.h"
#include "io/ProjectFile.h"
#include "model/Migrations.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
class AddsColour final : public FileVersion
{
public:
    int getNumber() const override { return 2; }
    juce::Result upgrade (juce::ValueTree& root) const override
    {
        root.setProperty ("colour", "blue", nullptr);
        return juce::Result::ok();
    }
};

class RenamesColour final : public FileVersion
{
public:
    int getNumber() const override { return 3; }
    juce::Result upgrade (juce::ValueTree& root) const override
    {
        root.setProperty ("tint", root["colour"], nullptr);
        root.removeProperty ("colour", nullptr);
        return juce::Result::ok();
    }
};

FileFormat createFormat()
{
    std::vector<std::unique_ptr<FileVersion>> versions;
    versions.push_back (std::make_unique<AddsColour>());
    versions.push_back (std::make_unique<RenamesColour>());
    return FileFormat ("THING", "version", std::move (versions));
}
} // namespace

TEST_CASE ("Old files pass every newer version in order", "[model][formats]")
{
    const FileFormat format = createFormat();
    CHECK (format.getCurrentVersion() == 3);

    juce::ValueTree oldest ("THING", {{"version", 1}});
    REQUIRE (format.upgrade (oldest).wasOk());
    CHECK (oldest["tint"].toString() == "blue");
    CHECK (static_cast<int> (oldest["version"]) == 3);

    juce::ValueTree second ("THING", {{"version", 2}, {"colour", "red"}});
    REQUIRE (format.upgrade (second).wasOk());
    CHECK (second["tint"].toString() == "red");

    juce::ValueTree current ("THING", {{"version", 3}, {"colour", "untouched"}});
    REQUIRE (format.upgrade (current).wasOk());
    CHECK (current["colour"].toString() == "untouched");
}

TEST_CASE ("Newer files ask for an update and stay untouched", "[model][formats]")
{
    const FileFormat format = createFormat();
    juce::ValueTree newer ("THING", {{"version", 4}, {"savedWith", "9.8.7"}});
    const juce::ValueTree before = newer.createCopy();
    const juce::Result result = format.upgrade (newer);
    CHECK (result.failed());
    CHECK (result.getErrorMessage().contains ("9.8.7"));
    CHECK (result.getErrorMessage().contains (SYNTRA_VERSION));
    CHECK (newer.isEquivalentTo (before));

    juce::ValueTree unknown ("THING");
    CHECK (format.upgrade (unknown).failed());
}

TEST_CASE ("Songs of every earlier version still open", "[model][formats]")
{
    const juce::File folder = juce::File (SYNTRA_SOURCE_DIR).getChildFile ("tests/fixtures/formats");
    for (int version = 1; version < kSchemaVersion; ++version)
    {
        const juce::File song = folder.getChildFile ("song-version" + juce::String (version) + ".xml");
        INFO (song.getFullPathName());
        REQUIRE (song.existsAsFile());
        juce::String error;
        const std::unique_ptr<Project> project = io::loadProject (song, error);
        REQUIRE (project != nullptr);
        CHECK_FALSE (project->getChannels().empty());
        CHECK (static_cast<int> (project->getState()[ids::schemaVersion]) == kSchemaVersion);
        CHECK_FALSE (io::isNewerProject (song));
    }
}

TEST_CASE ("Songs with the old solo open with the mutes from before it", "[model][formats]")
{
    const juce::File song = juce::File (SYNTRA_SOURCE_DIR).getChildFile ("tests/fixtures/formats/song-version2.xml");
    juce::String error;
    const std::unique_ptr<Project> project = io::loadProject (song, error);
    REQUIRE (project != nullptr);
    const std::vector<Channel> channels = project->getChannels();
    REQUIRE (channels.size() == 3);
    CHECK_FALSE (channels[0].isMuted());
    CHECK_FALSE (channels[1].isMuted());
    CHECK (channels[2].isMuted());
    CHECK (project->getSoloedChannelIds().isEmpty());
}

TEST_CASE ("Saved songs name their version, newer ones are recognised", "[model][formats]")
{
    const std::unique_ptr<Project> project = Project::createDefault();
    const juce::TemporaryFile file (".snt");
    REQUIRE (io::saveProject (*project, file.getFile()).wasOk());
    CHECK_FALSE (io::isNewerProject (file.getFile()));

    const juce::String text = project->toXmlString();
    CHECK (text.contains ("savedWith=\"" SYNTRA_VERSION "\""));
    const juce::TemporaryFile newer (".snt");
    newer.getFile().replaceWithText (text.replace ("schemaVersion=\"" + juce::String (kSchemaVersion) + "\"", "schemaVersion=\"99\""));
    CHECK (io::isNewerProject (newer.getFile()));
}
