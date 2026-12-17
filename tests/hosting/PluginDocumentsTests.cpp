#include "engine/BuiltinProcessor.h"
#include "hosting/PluginDocuments.h"
#include "hosting/PluginManager.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

#if JUCE_LINUX
namespace
{
struct DocumentsFixture
{
    DocumentsFixture() { documents.createDirectory(); }
    ~DocumentsFixture() { root.deleteRecursively(); }

    juce::File root = juce::File::createTempFile ("plugin-documents");
    juce::File documents = root.getChildFile ("Documents");
    PluginDocuments plugins{root.getChildFile ("Plugin data"), documents};
};

const juce::String kSurgePlugin ("/usr/lib/vst3/Surge XT.vst3");
} // namespace

TEST_CASE ("Surge XT keeps its folder out of the documents", "[hosting][documents]")
{
    const DocumentsFixture files;
    const juce::StringArray environment = files.plugins.getEnvironment (kSurgePlugin);
    REQUIRE (environment.size() == 1);
    const juce::File config (environment[0].fromFirstOccurrenceOf ("XDG_CONFIG_HOME=", false, false));
    CHECK (config.getChildFile ("user-dirs.dirs").loadFileAsString().contains (files.root.getChildFile ("Plugin data").getFullPathName()));
    CHECK_FALSE (files.plugins.getEnvironment ("https://surge-synthesizer.github.io/lv2/surge-xt").isEmpty());
    CHECK (files.plugins.getEnvironment ("/usr/lib/vst3/Vital.vst3").isEmpty());
}

TEST_CASE ("Surge XT keeps using a documents folder with own presets", "[hosting][documents]")
{
    const DocumentsFixture files;
    const juce::File folder = files.documents.getChildFile ("Surge XT");
    REQUIRE (folder.getChildFile ("Patches").createDirectory().wasOk());
    folder.getChildFile ("README.txt").replaceWithText ("hello");
    CHECK_FALSE (files.plugins.getEnvironment (kSurgePlugin).isEmpty());
    folder.getChildFile ("Patches/Mine.fxp").replaceWithText ("patch");
    CHECK (files.plugins.getEnvironment (kSurgePlugin).isEmpty());
}

TEST_CASE ("The real Surge XT uses the plugin data folder", "[.surge]")
{
    PluginManager& manager = PluginManager::getInstance();
    for (const char* format : {"VST3", "CLAP", "LV2"})
    {
        const juce::File old = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Surge XT");
        CHECK_FALSE (old.exists());
        const juce::String name = juce::String (format).toLowerCase();
        const PluginManager::ScanResult result = manager.scanFile (format, "/usr/lib/" + name + "/Surge XT." + name);
        INFO (format << " " << result.error);
        REQUIRE_FALSE (result.found.isEmpty());
        CHECK_FALSE (old.exists());
        juce::String error;
        const std::unique_ptr<juce::AudioPluginInstance> plugin =
            manager.createInstance (PluginManager::processorTypeFor (result.found.getFirst()), error);
        INFO (error);
        REQUIRE (plugin != nullptr);
        CHECK_FALSE (old.exists());
        const juce::String state = encodeProcessorState (*plugin);
        CHECK (state.isNotEmpty());
        const std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorAndMakeActive());
        CHECK (editor != nullptr);
        CHECK_FALSE (old.exists());
    }
}
#endif
