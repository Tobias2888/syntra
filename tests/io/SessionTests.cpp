#include "io/AppLog.h"
#include "io/CrashCapture.h"
#include "io/CrashReports.h"
#include "io/ProjectFile.h"
#include "io/Sessions.h"
#include "ui/ProjectLibrary.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <csignal>
#include <stdexcept>

using namespace syntra;

namespace
{
struct SessionFixture
{
    SessionFixture() { folder.createDirectory(); }
    ~SessionFixture() { folder.deleteRecursively(); }

    juce::File folder =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-session-" + juce::Uuid().toString());
    juce::String lockName = "syntra-test-" + juce::Uuid().toString();
};

const juce::String kCapture ("version=0.2.0\nsystem=Linux\nstarted=100\n== crash ==\ntime=160\nreason=SIGSEGV\nmessage=\nstack\n"
                             "/opt/someone/SYNTRA(+0x12)[0x55]\n/usr/lib/libc.so.6(abort+0xdf) [0x7f]\n");

void failWithException() { throw std::runtime_error ("test exception"); }
} // namespace

TEST_CASE ("A session that ends normally leaves nothing behind", "[io][sessions]")
{
    SessionFixture fixture;
    {
        const io::Sessions session (fixture.folder, fixture.lockName);
        CHECK (session.isOnlyInstance());
        session.getFolder().getChildFile ("crash.txt").replaceWithText ("text");
        CHECK (session.findLeftFolders().empty());
    }
    CHECK (fixture.folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
}

#if JUCE_LINUX || JUCE_MAC
TEST_CASE ("Two running programs keep their sessions apart", "[io][sessions]")
{
    SessionFixture fixture;
    const io::Sessions session (fixture.folder, fixture.lockName);
    session.getFolder().getChildFile ("crash.txt").replaceWithText ("text");
    setenv ("SYNTRA_TEST_SESSIONS", fixture.folder.getFullPathName().toRawUTF8(), 1);
    setenv ("SYNTRA_TEST_LOCK", fixture.lockName.toRawUTF8(), 1);
    juce::ChildProcess other;
    REQUIRE (other.start (
        juce::StringArray{juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), "[.session-helper]"}));
    const juce::String output = other.readAllProcessOutput();
    INFO (output);
    REQUIRE (other.waitForProcessToFinish (30000));
    CHECK (other.getExitCode() == 0);
    CHECK (session.getFolder().getChildFile ("crash.txt").existsAsFile());
    CHECK (session.isOnlyInstance());
}
#endif

TEST_CASE ("Helper: second session", "[.session-helper]")
{
    const juce::File root (juce::SystemStats::getEnvironmentVariable ("SYNTRA_TEST_SESSIONS", {}));
    const io::Sessions session (root, juce::SystemStats::getEnvironmentVariable ("SYNTRA_TEST_LOCK", {}));
    CHECK_FALSE (session.isOnlyInstance());
    CHECK (session.getFolder() == root.getChildFile ("1"));
    CHECK (session.findLeftFolders().empty());
}

TEST_CASE ("Unsaved songs of a crashed session are found", "[io][sessions]")
{
    SessionFixture fixture;
    const juce::File copy = fixture.folder.getChildFile ("0/songs/4/My song-autosave.snt");
    copy.create();
    io::Sessions::storeSongInfo (copy, fixture.folder.getChildFile ("My song.snt"), "My song");

    const io::Sessions session (fixture.folder, fixture.lockName);
    const std::vector<io::UnsavedSong> songs = session.findUnsavedSongs();
    REQUIRE (songs.size() == 1);
    CHECK (songs[0].name == "My song");
    CHECK (songs[0].original == fixture.folder.getChildFile ("My song.snt"));
    CHECK (songs[0].copy.existsAsFile());
    session.removeUnsavedSongs();
    CHECK (session.findUnsavedSongs().empty());
    CHECK (session.findLeftFolders().empty());
}

TEST_CASE ("Autosaves follow the song and disappear when it is saved", "[io][sessions]")
{
    SessionFixture fixture;
    const std::unique_ptr<Project> project = Project::createDefault();
    io::Autosaver autosaver (*project, nullptr, fixture.folder, 0);
    bool hasChanges = false;
    autosaver.isNeeded = [&hasChanges] { return hasChanges; };
    project->setBpm (99.0, nullptr);
    CHECK (autosaver.saveIfNeeded() == juce::File());

    hasChanges = true;
    const juce::File first = autosaver.saveIfNeeded();
    CHECK (first.existsAsFile());
    project->setName ("Renamed", nullptr);
    const juce::File second = autosaver.saveIfNeeded();
    CHECK (second.existsAsFile());
    CHECK_FALSE (first.existsAsFile());
    autosaver.discard();
    CHECK_FALSE (second.existsAsFile());
    CHECK (autosaver.saveIfNeeded() == juce::File());
}

TEST_CASE ("Crash reports contain no folders of the user", "[io][crash]")
{
    CHECK_FALSE (io::createCrashReport ("version=0.2.0\nstarted=1\n").has_value());
    const juce::String home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
    const std::optional<juce::String> text =
        io::createCrashReport (kCapture.replace ("message=", "message=cannot open " + home + "/secret.snt"));
    REQUIRE (text.has_value());
    CHECK_FALSE (text->contains (home));
    const juce::var report = juce::JSON::parse (*text);
    CHECK (report["message"].toString() == "cannot open ~/secret.snt");
    CHECK (static_cast<int> (report["seconds"]) == 60);
    REQUIRE (report["stack"].size() == 2);
    CHECK (report["stack"][0].toString() == "SYNTRA(+0x12)");
    CHECK (report["stack"][1].toString() == "libc.so.6(abort+0xdf)");
}

TEST_CASE ("Crashes are kept for sending only with permission", "[io][crash]")
{
    SessionFixture fixture;
    const juce::File logs = fixture.folder.getChildFile ("logs");
    io::CrashReports reports (fixture.folder.getChildFile ("reports"), {});
    const io::CrashHandling handling = GENERATE (io::CrashHandling::OnlyLog, io::CrashHandling::WaitForAnswer, io::CrashHandling::Send);
    const int numSent = handling == io::CrashHandling::Send ? 1 : 0;
    const int numAsked = handling == io::CrashHandling::WaitForAnswer ? 1 : 0;
    const juce::File crashed = fixture.folder.getChildFile ("left-1");
    const juce::File stopped = fixture.folder.getChildFile ("left-2");
    crashed.getChildFile (io::kCrashFile).create();
    crashed.getChildFile (io::kCrashFile).replaceWithText (kCapture);
    stopped.getChildFile (io::kCrashFile).create();
    CHECK (reports.collect ({crashed, stopped}, logs, handling) == 1);
    CHECK (reports.countWaiting() == numSent);
    CHECK (reports.countUnanswered() == numAsked);
    CHECK_FALSE (reports.hasAddress());
    CHECK (logs.getNumberOfChildFiles (juce::File::findFiles) == 1);
    CHECK_FALSE (crashed.exists());
    CHECK_FALSE (stopped.exists());

    reports.sendNow();
    CHECK (reports.countWaiting() == numSent);
    if (GENERATE (true, false))
    {
        reports.approve();
        CHECK (reports.countWaiting() == numSent + numAsked);
        CHECK (reports.countUnanswered() == 0);
    }
    reports.clear();
    CHECK (reports.countWaiting() == 0);
    CHECK (reports.countUnanswered() == 0);
}

TEST_CASE ("The log hides the home folder and old logs are removed", "[io][log]")
{
    SessionFixture fixture;
    const juce::String home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
    for (int i = 0; i < 15; ++i)
    {
        fixture.folder.getChildFile ("SYNTRA 2020-01-01 00-00-" + juce::String (i).paddedLeft ('0', 2) + ".log").create();
    }
    io::AppLog log (fixture.folder);
    log.logMessage ("Opened " + home + "/song.snt");
    const juce::String text = log.getFile().loadFileAsString();
    CHECK (text.contains ("Opened ~/song.snt"));
    CHECK (text.contains (SYNTRA_VERSION));
    CHECK (fixture.folder.getNumberOfChildFiles (juce::File::findFiles) == 10);
}

TEST_CASE ("Songs in the project folder return to the list once", "[ui][library]")
{
    SessionFixture fixture;
    fixture.folder.getChildFile ("Lost.snt").create();
    fixture.folder.getChildFile ("Known.snt").create();
    juce::PropertiesFile properties (fixture.folder.getChildFile ("test.settings"), juce::PropertiesFile::Options());
    properties.setValue ("recentProjects", fixture.folder.getChildFile ("Known.snt").getFullPathName());
    ProjectLibrary library (properties);
    library.addSongsFrom ({fixture.folder.getFullPathName()});
    REQUIRE (library.getRecents().size() == 2);
    CHECK (library.getRecents()[1].endsWith ("Lost.snt"));

    library.removeRecent (library.getRecents()[1]);
    library.addSongsFrom ({fixture.folder.getFullPathName()});
    CHECK (library.getRecents().size() == 1);
}

TEST_CASE ("Helper: crash this process", "[.crash-helper]")
{
    const juce::String file = juce::SystemStats::getEnvironmentVariable ("SYNTRA_TEST_CRASH_FILE", {});
    REQUIRE (file.isNotEmpty());
    REQUIRE (io::startCrashCapture (juce::File (file)));
    if (juce::SystemStats::getEnvironmentVariable ("SYNTRA_TEST_CRASH", {}) == "signal")
    {
        std::raise (SIGSEGV);
    }
    []() noexcept { failWithException(); }();
}

TEST_CASE ("Helper: send the crash", "[.crash-sender]")
{
    const juce::File session (juce::SystemStats::getEnvironmentVariable ("SYNTRA_TEST_SESSION", {}));
    io::CrashReports reports (session.getSiblingFile ("reports"), juce::SystemStats::getEnvironmentVariable ("SYNTRA_TEST_REPORT_URL", {}));
    CHECK (reports.collect ({session}, session.getSiblingFile ("logs"), io::CrashHandling::WaitForAnswer) == 1);
    reports.sendNow();
    CHECK (reports.countUnanswered() == 1);
    reports.approve();
    reports.sendNow();
    CHECK (reports.countWaiting() == 0);
}
