#include "instruments/MovedSounds.h"
#include "ui/DemoProject.h"
#include "ui/FolderMerge.h"
#include "ui/Preferences.h"
#include "ui/ProjectLibrary.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct MergeFixture
{
    MergeFixture()
    {
        for (const juce::File& folder : {main, first, second})
        {
            folder.createDirectory();
        }
    }
    ~MergeFixture()
    {
        setProjectFolders ({});
        root.deleteRecursively();
    }

    void write (const juce::File& file, const juce::String& text) const
    {
        file.getParentDirectory().createDirectory();
        file.replaceWithText (text);
    }

    juce::StringArray getAlternatives() const { return {first.getFullPathName(), second.getFullPathName()}; }

    void merge() const
    {
        for (const FileMove& move : planFolderMerge (main, getAlternatives()))
        {
            CHECK (moveFileSafely (move));
        }
    }

    juce::File root =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-merge-" + juce::Uuid().toString());
    juce::File main = root.getChildFile ("main");
    juce::File first = root.getChildFile ("first");
    juce::File second = root.getChildFile ("second");
};
} // namespace

TEST_CASE ("Merging moves songs, recordings and exports and leaves everything else", "[ui][merge]")
{
    const MergeFixture files;
    files.write (files.first.getChildFile ("Song.snt"), "song");
    files.write (files.first.getChildFile ("Recordings/Take.wav"), "take");
    files.write (files.second.getChildFile ("Exports/Stems/Bass.wav"), "bass");
    files.write (files.second.getChildFile ("Letter.txt"), "private");
    files.write (files.second.getChildFile ("Other/Song 2.snt"), "other");
    const juce::Time changed (2020, 4, 3, 12, 0);
    files.first.getChildFile ("Song.snt").setLastModificationTime (changed);

    files.merge();
    CHECK (files.main.getChildFile ("Song.snt").loadFileAsString() == "song");
    CHECK (files.main.getChildFile ("Song.snt").getLastModificationTime() == changed);
    CHECK (files.main.getChildFile ("Recordings/Take.wav").loadFileAsString() == "take");
    CHECK (files.main.getChildFile ("Exports/Stems/Bass.wav").loadFileAsString() == "bass");
    CHECK_FALSE (files.first.getChildFile ("Song.snt").exists());
    CHECK_FALSE (files.first.getChildFile ("Recordings/Take.wav").exists());
    CHECK (files.second.getChildFile ("Letter.txt").exists());
    CHECK (files.second.getChildFile ("Other/Song 2.snt").exists());
    CHECK (files.main.getNumberOfChildFiles (juce::File::findFiles, "*.part") == 0);
    CHECK (planFolderMerge (files.main, files.getAlternatives()).empty());
}

TEST_CASE ("Merging never replaces a file with the same name", "[ui][merge]")
{
    const MergeFixture files;
    files.write (files.main.getChildFile ("Song.snt"), "main");
    files.write (files.first.getChildFile ("Song.snt"), "first");
    files.write (files.first.getChildFile ("New.snt"), "first");
    files.write (files.second.getChildFile ("New.snt"), "second");

    files.merge();
    CHECK (files.main.getChildFile ("Song.snt").loadFileAsString() == "main");
    CHECK (files.first.getChildFile ("Song.snt").loadFileAsString() == "first");
    CHECK (files.main.getChildFile ("New.snt").loadFileAsString() == "first");
    CHECK (files.second.getChildFile ("New.snt").loadFileAsString() == "second");
    CHECK_FALSE (moveFileSafely ({files.first.getChildFile ("Song.snt"), files.main.getChildFile ("Song.snt")}));
    CHECK (files.first.getChildFile ("Song.snt").exists());
}

TEST_CASE ("Merging waits for the project folder and a stopped move keeps the original", "[ui][merge]")
{
    const MergeFixture files;
    const juce::File song = files.first.getChildFile ("Song.snt");
    files.write (song, "song");
    CHECK (planFolderMerge (files.root.getChildFile ("unplugged"), files.getAlternatives()).empty());
    CHECK (planFolderMerge (files.first, {files.first.getFullPathName()}).empty());

    CHECK_FALSE (moveFileSafely ({song, files.main.getChildFile ("Song.snt")}, [] { return true; }));
    CHECK (song.loadFileAsString() == "song");
    CHECK (files.main.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
}

TEST_CASE ("The song list keeps the place of moved songs", "[ui][merge]")
{
    const juce::TemporaryFile temporary (".settings");
    juce::PropertiesFile file (temporary.getFile(), juce::PropertiesFile::Options());
    file.setValue ("recentProjects", "/a/One.snt\n/a/Two.snt\n/a/Three.snt");
    ProjectLibrary library (file);
    const juce::String id = library.addGroup ("Album");
    library.setInGroup (id, "/a/Three.snt", true);

    library.rename ("/a/Two.snt", "/main/Two.snt");
    library.rename ("/a/Three.snt", "/main/Three.snt");
    library.rename ("/a/Unknown.snt", "/main/Unknown.snt");
    CHECK (library.getRecents() == juce::StringArray ({"/a/One.snt", "/main/Two.snt", "/main/Three.snt"}));
    CHECK (library.getGroups().front().songs == juce::StringArray ({"/main/Three.snt"}));
}

TEST_CASE ("Songs find their recordings after merging", "[ui][merge]")
{
    const MergeFixture files;
    const juce::File take = files.first.getChildFile ("Recordings/Take.wav");
    const juce::File kick = files.first.getChildFile ("Kick.wav");
    files.write (take, "take");
    files.write (files.main.getChildFile ("Recordings/Kick.wav"), "another kick");
    const std::unique_ptr<Project> project = createEmptyProject();
    const juce::String takeId = project->addAudioFile (take.getFullPathName(), nullptr).getId();
    const juce::String kickId = project->addAudioFile (kick.getFullPathName(), nullptr).getId();

    files.merge();
    setProjectFolders ({files.main.getFullPathName(), files.first.getFullPathName()});
    relinkMovedSounds (*project);
    CHECK (project->findAudioFile (takeId).getPath() == files.main.getChildFile ("Recordings/Take.wav").getFullPathName());
    CHECK (project->findAudioFile (kickId).getPath() == kick.getFullPathName());
}
