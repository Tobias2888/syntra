#include "engine/Engine.h"
#include "hosting/PluginManager.h"
#include "instruments/Instruments.h"
#include "ui/DemoProject.h"
#include "ui/InstrumentPanel.h"
#include "ui/MixerView.h"
#include "ui/PluginLibrary.h"
#include "ui/PluginSettings.h"
#include "ui/PluginView.h"
#include "ui/Preferences.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
juce::PluginDescription describePlugin (const juce::String& name, const juce::String& format, bool isInstrument)
{
    juce::PluginDescription plugin;
    plugin.name = name;
    plugin.manufacturerName = "Maker";
    plugin.pluginFormatName = format;
    plugin.fileOrIdentifier = "/nowhere/" + name + "." + format.toLowerCase();
    plugin.uniqueId = plugin.fileOrIdentifier.hashCode();
    plugin.isInstrument = isInstrument;
    return plugin;
}

struct PluginFixture
{
    PluginFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        known.clear();
        PluginManager::getInstance().setScannerExecutable (juce::File ("/nowhere/scanner"));
        for (const char* format : {"LV2", "VST3", "CLAP"})
        {
            known.addType (describePlugin ("Synth One", format, true));
        }
        known.addType (describePlugin ("Echo", "CLAP", false));
        known.addType (describePlugin ("Echo", "LV2", false));
    }

    ~PluginFixture()
    {
        known.clear();
        PluginManager::getInstance().setScannerExecutable ({});
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    SyntraLookAndFeel lookAndFeel;
    juce::KnownPluginList& known = PluginManager::getInstance().getKnownPluginList();
    std::unique_ptr<Project> project = createDemoProject();
    Engine engine{project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512}};
    UiContext context{*project, engine};
};
} // namespace

TEST_CASE ("Plugins are listed once per name, VST3 first", "[ui][plugins]")
{
    PluginFixture ui;
    const std::vector<Asset> instruments = getPluginAssets (Asset::Kind::Instrument);
    REQUIRE (instruments.size() == 1);
    CHECK (instruments.front().name == "Synth One");
    CHECK (instruments.front().value.startsWith ("plugin:VST3:"));

    const std::vector<Asset> effects = getPluginAssets (Asset::Kind::Effect);
    REQUIRE (effects.size() == 1);
    CHECK (effects.front().value.startsWith ("plugin:CLAP:"));
    CHECK (getPlugins().size() == 5);

    const std::optional<Asset> dragged = Asset::fromDescription (instruments.front().toDescription());
    REQUIRE (dragged.has_value());
    CHECK (dragged->value == instruments.front().value);
}

TEST_CASE ("Processors have readable names", "[ui][plugins]")
{
    PluginFixture ui;
    CHECK (getProcessorName (getPluginAssets (Asset::Kind::Effect).front().value) == "Echo");
    CHECK (getProcessorName ("plugin:VST3:/some/folder/Lost Synth.vst3:12") == "Lost Synth");
    CHECK (getProcessorName ("plugin:VST3:C:\\Plugins\\Lost Synth.vst3:12") == "Lost Synth");
    CHECK_FALSE (getProcessorName (makeBuiltinProcessorType ("eq")).isEmpty());
    CHECK (isPluginType ("plugin:CLAP:/a.clap:0"));
    CHECK_FALSE (isPluginType (makeBuiltinProcessorType ("eq")));
}

TEST_CASE ("A missing plugin is shown as missing and keeps its state", "[ui][plugins]")
{
    PluginFixture ui;
    const juce::String type = "plugin:VST3:/nowhere/Lost Synth.vst3:12";
    Channel channel = ui.project->addChannel ("Lost", type, nullptr);
    channel.setProcessorState ("abc", nullptr);
    ui.project->getInsert (1).setSlotProcessor (0, type, nullptr);
    ui.context.selectChannel (channel.getId());
    ui.context.selectInsert (1);

    for (const ProcessorPlace& place : {ProcessorPlace{channel.getId()}, ProcessorPlace{{}, 1, 0}})
    {
        PluginView view (ui.context, place);
        const juce::Rectangle<int> size = view.getPreferredSize();
        view.setSize (size.getWidth(), size.getHeight());
        CHECK_FALSE (view.hasEditor());
        CHECK_FALSE (view.isResizable());
        CHECK (view.shows (type));
        CHECK (view.getTitle().startsWith ("Lost Synth"));
        CHECK (view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
        view.storeChanges();
    }

    InstrumentPanel panel (ui.context);
    panel.setSize (600, 400);
    CHECK (panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
    MixerView mixer (ui.context);
    mixer.setSize (900, 400);
    CHECK (mixer.createComponentSnapshot (mixer.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
    CHECK (channel.getProcessorState() == "abc");
}

TEST_CASE ("Plugin folders are changed and remembered", "[ui][plugins]")
{
    PluginFixture ui;
    PluginSettings settings (true, {"/one"});
    juce::StringArray folders;
    settings.onChanged = [&folders] (bool, const juce::StringArray& changed) { folders = changed; };
    settings.setSize (520, 560);
    CHECK (settings.getNumPlugins() == 5);
    settings.addFolder ("/two");
    settings.addFolder ("/two");
    CHECK (folders == juce::StringArray ("/one", "/two"));
    settings.removeFolder (0);
    CHECK (folders == juce::StringArray ("/two"));

    const juce::TemporaryFile file (".settings");
    juce::PropertiesFile properties (file.getFile(), juce::PropertiesFile::Options());
    Preferences preferences;
    preferences.findsPlugins = false;
    preferences.pluginFolders = {"/one", "/two"};
    preferences.store (properties);
    const Preferences loaded = Preferences::load (properties);
    CHECK_FALSE (loaded.findsPlugins);
    CHECK (loaded.pluginFolders == preferences.pluginFolders);
}

TEST_CASE ("The plugins folder is created in the project folder", "[ui][plugins]")
{
    const juce::File root = juce::File::createTempFile ("plugin-folder");
    root.createDirectory();
    Preferences preferences;
    preferences.projectFolder = root;
    PluginLibrary& library = PluginLibrary::getInstance();
    library.findPluginFolder = [&preferences] { return preferences.getPluginFolder(); };
    CHECK (library.getPluginFolder() == root.getChildFile ("Plugins"));
    CHECK (root.getChildFile ("Plugins").isDirectory());
    library.findPluginFolder = nullptr;
    CHECK (library.getPluginFolder() == juce::File());
    root.deleteRecursively();
}
