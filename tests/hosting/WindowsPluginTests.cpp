#include "hosting/PluginManager.h"
#include "hosting/WindowsPlugins.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct WindowsFixture
{
    WindowsFixture()
    {
        root.createDirectory();
        for (const char* format : {"vst3", "clap"})
        {
            write (yabridge.getChildFile ("libyabridge-chainloader-" + juce::String (format) + ".so"), "loader");
        }
    }

    ~WindowsFixture() { root.deleteRecursively(); }

    static juce::File write (const juce::File& file, const juce::String& text)
    {
        file.create();
        file.replaceWithText (text);
        return file;
    }

    juce::File root = juce::File::createTempFile ("windows-plugins");
    juce::File yabridge = root.getChildFile ("yabridge");
    juce::File plugins = root.getChildFile ("Plugins");
    WindowsPlugins windows{root.getChildFile ("data"), yabridge};
};
} // namespace

TEST_CASE ("Windows plugins are told apart from native ones", "[hosting][windows]")
{
    WindowsFixture files;
    const juce::File single = files.write (files.plugins.getChildFile ("Single.vst3"), "MZ binary");
    const juce::File native = files.write (files.plugins.getChildFile ("Native.clap"), "ELF binary");
    const juce::File bundle = files.plugins.getChildFile ("Bundle.vst3");
    const juce::File binary = files.write (bundle.getChildFile ("Contents/x86_64-win/Bundle.vst3"), "MZ binary");
    const juce::File both = files.plugins.getChildFile ("Both.vst3");
    files.write (both.getChildFile ("Contents/x86_64-win/Both.vst3"), "MZ binary");
    files.write (both.getChildFile ("Contents/x86_64-linux/Both.so"), "ELF binary");

    CHECK (WindowsPlugins::findWindowsBinary (single) == single);
    CHECK (WindowsPlugins::findWindowsBinary (native) == juce::File());
    CHECK (WindowsPlugins::findWindowsBinary (bundle) == binary);
    CHECK (WindowsPlugins::findWindowsBinary (both) == juce::File());
}

TEST_CASE ("64-bit Wine prefixes are recognised", "[hosting][windows]")
{
    WindowsFixture files;
    const juce::File prefix = files.root.getChildFile ("prefix");
    CHECK_FALSE (WindowsPlugins::is64BitPrefix (prefix));
    files.write (prefix.getChildFile ("system.reg"), "WINE REGISTRY Version 2\n;; All keys\n\n#arch=win32\n");
    CHECK_FALSE (WindowsPlugins::is64BitPrefix (prefix));
    files.write (prefix.getChildFile ("system.reg"), "WINE REGISTRY Version 2\n;; All keys\n\n#arch=win64\n");
    CHECK (WindowsPlugins::is64BitPrefix (prefix));
}

#if !JUCE_WINDOWS
TEST_CASE ("Windows plugins get a bridge that disappears with them", "[hosting][windows]")
{
    WindowsFixture files;
    const juce::File vst3 = files.write (files.plugins.getChildFile ("One.vst3"), "MZ binary");
    const juce::File clap = files.write (files.plugins.getChildFile ("Two.clap"), "MZ binary");

    const juce::File vst3Bridge = files.windows.createBridge (vst3, "VST3");
    CHECK (vst3Bridge.getFileName() == "One.vst3");
    CHECK (vst3Bridge.getChildFile ("Contents/x86_64-linux/One.so").loadFileAsString() == "loader");
    CHECK (vst3Bridge.getChildFile ("Contents/x86_64-win/One.vst3").getLinkedTarget() == vst3);
    CHECK (vst3Bridge.getLastModificationTime().toMilliseconds() / 1000 == vst3.getLastModificationTime().toMilliseconds() / 1000);

    const juce::File clapBridge = files.windows.createBridge (clap, "CLAP");
    CHECK (clapBridge.loadFileAsString() == "loader");
    CHECK (clapBridge.withFileExtension (".clap-win").getLinkedTarget() == clap);
    CHECK (files.windows.createBridge (clap, "CLAP") == clapBridge);

    vst3.deleteFile();
    files.windows.removeStaleBridges();
    CHECK_FALSE (vst3Bridge.exists());
    CHECK (clapBridge.exists());
    CHECK_FALSE (files.windows.canLoad (vst3Bridge.getFullPathName()));
    CHECK (files.windows.canLoad ("/usr/lib/vst3/Native.vst3"));

    clap.deleteFile();
    files.windows.removeStaleBridges();
    CHECK_FALSE (clapBridge.exists());
    CHECK_FALSE (clapBridge.withFileExtension (".clap-win").isSymbolicLink());
}

TEST_CASE ("LV2 bundles for Windows are skipped", "[hosting][windows]")
{
    WindowsFixture files;
    const juce::File windowsBundle = files.plugins.getChildFile ("Windows.lv2");
    const juce::File nativeBundle = files.plugins.getChildFile ("Native.lv2");
    files.write (windowsBundle.getChildFile ("plugin.dll"), "MZ binary");
    files.write (nativeBundle.getChildFile ("plugin.so"), "ELF binary");
    const juce::StringArray found{windowsBundle.getFullPathName(), nativeBundle.getFullPathName()};
    CHECK (files.windows.replaceWithBridges (found, "LV2") == juce::StringArray (nativeBundle.getFullPathName()));
}
#endif

TEST_CASE ("A real Windows plugin runs through Wine", "[.windowsplugins]")
{
    const juce::File folder (juce::SystemStats::getEnvironmentVariable ("SYNTRA_WINDOWS_PLUGINS", "/nowhere"));
    PluginManager& manager = PluginManager::getInstance();
    if (!folder.isDirectory() || manager.getWindowsPlugins().getSupport() != WindowsPlugins::Support::Ready)
        SKIP ("Needs Wine, yabridge and SYNTRA_WINDOWS_PLUGINS=<folder>");

    manager.setScannerExecutable (juce::File (SYNTRA_SCANNER_PATH));
    manager.scanAll ({folder.getFullPathName()});
    int numLoaded = 0;
    for (const juce::PluginDescription& plugin : manager.getKnownPluginList().getTypes())
    {
        if (!plugin.fileOrIdentifier.contains ("Windows plugins"))
            continue;

        INFO (plugin.name << " " << plugin.pluginFormatName);
        juce::String error;
        const std::unique_ptr<juce::AudioPluginInstance> instance =
            manager.createInstance (PluginManager::processorTypeFor (plugin), error);
        CHECK (error == "");
        REQUIRE (instance != nullptr);
        instance->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> buffer (juce::jmax (2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()), 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        float loudest = 0.0f;
        for (int block = 0; block < 100; ++block)
        {
            buffer.clear();
            if (block == 0 && !plugin.isInstrument)
            {
                buffer.setSample (0, 0, 1.0f);
                buffer.setSample (1, 0, 1.0f);
            }
            instance->processBlock (buffer, midi);
            midi.clear();
            loudest = block > 0 ? juce::jmax (loudest, buffer.getMagnitude (0, 512)) : loudest;
        }
        UNSCOPED_INFO ("loudest " << loudest);
        CHECK ((plugin.isInstrument || loudest > 0.0f));

        if (instance->hasEditor())
        {
            const std::unique_ptr<juce::AudioProcessorEditor> editor (instance->createEditorAndMakeActive());
            REQUIRE (editor != nullptr);
            CHECK (editor->getWidth() > 100);
        }
        instance->releaseResources();
        ++numLoaded;
    }
    CHECK (numLoaded > 0);
}
