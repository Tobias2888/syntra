#include "content/WindowsRuntime.h"
#include "hosting/WindowsPlugins.h"

#include <juce_cryptography/juce_cryptography.h>

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

#if JUCE_LINUX && JUCE_INTEL && JUCE_64BIT
namespace
{
constexpr const char* kFakeWine =
    "#!/bin/sh\n"
    "if [ \"$1\" = wineboot ]; then printf 'WINE REGISTRY Version 2\\n\\n#arch=win64\\n' > \"$WINEPREFIX/system.reg\"; fi\n";

struct RuntimeFixture
{
    RuntimeFixture()
    {
        packages.wine = pack ("wine-1.0", {"bin/wine", "bin/wineserver"});
        packages.yabridge = pack ("yabridge", {"libyabridge-chainloader-vst3.so", "libyabridge-chainloader-clap.so"});
    }

    ~RuntimeFixture() { root.deleteRecursively(); }

    ContentPackage pack (const juce::String& name, const juce::StringArray& files) const
    {
        for (const juce::String& file : files)
        {
            root.getChildFile (name).getChildFile (file).create();
            root.getChildFile (name).getChildFile (file).replaceWithText (kFakeWine, false, false, "\n");
            root.getChildFile (name).getChildFile (file).setExecutePermission (true);
        }
        const juce::File archive = root.getChildFile (name + ".tar.gz");
        juce::ChildProcess tar;
        tar.start (juce::StringArray{"tar", "-czf", archive.getFullPathName(), "-C", root.getFullPathName(), name}, 0);
        tar.waitForProcessToFinish (10000);
        return {juce::URL (archive).toString (false), juce::SHA256 (archive).toHexString(), archive.getSize()};
    }

    InstrumentDownload::State install() const
    {
        return installWindowsRuntime (packages, windows.getRuntimeFolder(), [] { return false; }, [] (int) {});
    }

    juce::File root = juce::File::createTempFile ("windows-runtime");
    WindowsPlugins windows{root.getChildFile ("data"), {}};
    WindowsRuntimePackages packages;
};
} // namespace

TEST_CASE ("SYNTRA installs and uses its own Windows runtime", "[content][windows]")
{
    RuntimeFixture fixture;
    CHECK_FALSE (fixture.windows.hasOwnRuntime());
    REQUIRE (fixture.install() == InstrumentDownload::State::Finished);
    CHECK (fixture.windows.hasOwnRuntime());
    CHECK_FALSE (fixture.windows.getEnvironment().joinIntoString (" ").contains ("WINELOADER"));
    REQUIRE (fixture.windows.setUpDrive());
    CHECK (fixture.windows.getSupport() == WindowsPlugins::Support::Ready);
    const juce::File runtime = fixture.windows.getRuntimeFolder();
    const juce::StringArray environment = fixture.windows.getEnvironment();
    CHECK (environment.contains ("WINELOADER=" + runtime.getChildFile ("wine/bin/wine").getFullPathName()));
    CHECK (environment.contains ("XDG_DATA_HOME=" + runtime.getChildFile ("share").getFullPathName()));
    CHECK (runtime.getChildFile ("share").getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);
    CHECK (fixture.install() == InstrumentDownload::State::Finished);
}

TEST_CASE ("Plugins installed before move to SYNTRA's own Windows drive", "[content][windows]")
{
    RuntimeFixture fixture;
    const juce::File data = fixture.root.getChildFile ("data");
    const juce::File old = data.getChildFile ("Wine/drive_c");
    const juce::String plugin = "Program Files/Common Files/VST3/One.vst3";
    const juce::String settings = "users/me/AppData/Roaming/one.ini";
    for (const juce::String& path : {plugin, settings, juce::String ("windows/system.ini")})
    {
        old.getChildFile (path).create();
        old.getChildFile (path).replaceWithText (path);
    }
    old.getSiblingFile ("system.reg").replaceWithText ("WINE REGISTRY Version 2\n\n#arch=win64\n");
    CHECK_FALSE (fixture.windows.setUpDrive());
    CHECK_FALSE (data.getChildFile ("Drive").exists());

    REQUIRE (fixture.install() == InstrumentDownload::State::Finished);
    data.getChildFile ("Drive/half finished").createDirectory();
    data.getChildFile ("Drive.part/half finished").createDirectory();
    REQUIRE (fixture.windows.setUpDrive());
    CHECK_FALSE (data.getChildFile ("Drive/half finished").exists());
    CHECK_FALSE (data.getChildFile ("Drive.part").exists());
    const juce::File drive = data.getChildFile ("Drive/drive_c");
    CHECK (drive.getChildFile (plugin).loadFileAsString() == plugin);
    CHECK (drive.getChildFile (settings).loadFileAsString() == settings);
    CHECK_FALSE (drive.getChildFile ("windows/system.ini").exists());
    CHECK (old.getChildFile (plugin).existsAsFile());
}

TEST_CASE ("Only the known Wine file gets its screen sync completed", "[content][windows]")
{
    const RuntimeFixture fixture;
    const juce::File dxgi = fixture.root.getChildFile ("dxgi.dll");
    juce::MemoryBlock data (518225, true);
    dxgi.replaceWithData (data.getData(), data.getSize());
    CHECK_FALSE (completeScreenSync (dxgi));
    juce::MemoryBlock original;
    original.loadFromHexString ("4883ec388b0526d202004c8d155fe200008d50018915 16d202000fb6");
    data.copyFrom (original.getData(), 0x7e00, original.getSize());
    dxgi.replaceWithData (data.getData(), data.getSize());
    CHECK (completeScreenSync (dxgi));
    CHECK_FALSE (completeScreenSync (dxgi));
    CHECK (dxgi.getSize() == 518225);
}

TEST_CASE ("A damaged Windows runtime is not installed", "[content][windows]")
{
    RuntimeFixture fixture;
    fixture.packages.wine.sha256 = juce::String::repeatedString ("0", 64);
    CHECK (fixture.install() == InstrumentDownload::State::Damaged);
    CHECK_FALSE (fixture.windows.hasOwnRuntime());
    CHECK_FALSE (fixture.windows.getRuntimeFolder().getChildFile ("wine").exists());
}

TEST_CASE ("Wine variables are only set for bridged plugins", "[hosting][windows]")
{
    RuntimeFixture fixture;
    setenv ("WINEARCH", "win32", 1);
    {
        const ScopedWineEnvironment native (fixture.windows, "/usr/lib/vst3/Native.vst3");
        CHECK (juce::String (std::getenv ("WINEARCH")) == "win32");
    }
    {
        const ScopedWineEnvironment bridged (fixture.windows, fixture.root.getChildFile ("data/Bridges/One.vst3").getFullPathName());
        CHECK (juce::String (std::getenv ("WINEARCH")) == "win64");
    }
    CHECK (juce::String (std::getenv ("WINEARCH")) == "win32");
    unsetenv ("WINEARCH");
}
#endif
