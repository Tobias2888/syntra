#include "engine/Engine.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"
#include "io/ProjectFile.h"
#include "io/Render.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
/** Dragonfly Reverb, downloaded by `python3 scripts/fetch_content.py fetch dragonfly-reverb` and extracted. */
juce::File dragonflyFolder()
{
    return juce::File (SYNTRA_SOURCE_DIR).getChildFile ("content/cache/dragonfly-reverb/extracted/dragonfly-reverb-3.2.10");
}

float tailDb (const juce::AudioBuffer<float>& b, double fromSec, double toSec)
{
    return juce::Decibels::gainToDecibels (b.getRMSLevel (0, (int) (fromSec * 48000), (int) ((toSec - fromSec) * 48000)), -120.0f);
}
} // namespace

TEST_CASE ("processorType strings for plugins round-trip", "[hosting]")
{
    juce::PluginDescription d;
    d.pluginFormatName = "VST3";
    d.fileOrIdentifier = "C:\\Program Files\\Common Files\\VST3\\Thing.vst3";
    d.uniqueId = 123456;
    const auto type = PluginManager::processorTypeFor (d);
    juce::String format, file;
    int uid = 0;
    REQUIRE (PluginManager::parseProcessorType (type, format, file, uid));
    CHECK (format == "VST3");
    CHECK (file == d.fileOrIdentifier); // colons inside the path survive
    CHECK (uid == 123456);
    CHECK_FALSE (PluginManager::parseProcessorType ("builtin:eq", format, file, uid));
}

TEST_CASE ("Missing plugins fail cleanly and keep their state in the model", "[hosting]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    auto ch = project->addChannel ("Gone", "plugin:VST3:/nowhere/Missing.vst3:42", nullptr);
    ch.setProcessorState ("c29tZSBzdGF0ZQ==", nullptr);
    Engine engine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
    CHECK (engine.getChannelProcessor (ch.getId()) == nullptr);
    io::storeProcessorStates (*project, engine);
    CHECK (ch.getProcessorState() == "c29tZSBzdGF0ZQ=="); // untouched
    juce::AudioBuffer<float> out (2, 512);
    engine.renderOffline (out); // renders without the missing channel
}

TEST_CASE ("A real VST3, LV2 and CLAP reverb in a mixer slot", "[hosting][plugins]")
{
    const auto folder = dragonflyFolder();
    if (!folder.isDirectory())
        SKIP ("Dragonfly Reverb not downloaded (python3 scripts/fetch_content.py fetch dragonfly-reverb, then extract)");

    registerCoreBuiltins();
    auto& pm = PluginManager::getInstance();
    pm.setScannerExecutable (juce::File (SYNTRA_SCANNER_PATH));

    for (auto [format, file] : {std::pair<juce::String, juce::String>{"VST3", "DragonflyRoomReverb.vst3"},
                                {"LV2", "DragonflyRoomReverb.lv2"},
                                {"CLAP", "DragonflyRoomReverb.clap"}})
    {
        INFO (format);
        auto scan = pm.scanFile (format, folder.getChildFile (file).getFullPathName());
        REQUIRE (scan.error.isEmpty());
        REQUIRE (scan.found.size() >= 1);
        const auto type = PluginManager::processorTypeFor (scan.found[0]);

        registerCoreBuiltins();
        auto project = Project::createDefault();
        project->setBpm (120.0, nullptr);
        auto ch = project->addChannel ("Tone", "builtin:testtone", nullptr);
        ch.setMixerInsert (1, nullptr);
        auto pattern = project->getCurrentPattern();
        pattern.setLengthTicks (1920, nullptr);
        pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 480, 69, 1.0f, nullptr); // 0.25 s note

        io::RenderOptions options;
        options.mode = PlayMode::Pattern;
        options.tailSeconds = 1.5;
        juce::AudioBuffer<float> dry, wet;
        REQUIRE (io::renderToBuffer (*project, options, dry).wasOk());

        project->getInsert (1).setSlotProcessor (0, type, nullptr);
        REQUIRE (io::renderToBuffer (*project, options, wet).wasOk());

        // the test tone ends ~0.4 s; with the reverb there is a tail afterwards
        CHECK (tailDb (dry, 0.6, 1.2) < -90.0f);
        CHECK (tailDb (wet, 0.6, 1.2) > tailDb (dry, 0.6, 1.2) + 30.0f);

        // state round trip through the model
        Engine engine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
        auto* plugin = engine.getSlotProcessor (1, 0);
        REQUIRE (plugin != nullptr);
        CHECK (plugin->getName().containsIgnoreCase ("Room"));

        if (format == "CLAP") // our own CLAP host: the plugin's GUI embeds into an editor window
        {
            REQUIRE (plugin->hasEditor());
            std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorAndMakeActive());
            REQUIRE (editor != nullptr);
            CHECK (editor->getWidth() > 100);
            CHECK (editor->getHeight() > 100);
            editor->addToDesktop (0);
            editor->setVisible (true); // attaches the plugin's view
            editor->setVisible (false);
            editor.reset();
            CHECK (plugin->getActiveEditor() == nullptr);
        }
        io::storeProcessorStates (*project, engine);
        CHECK (project->getInsert (1).getSlot (0).getProcessorState().isNotEmpty());
    }
}

#if !JUCE_WINDOWS
namespace
{
/** A stand-in for syntra-scanner: a shell script. Restores the real scanner when it goes out of scope. */
struct FakeScanner
{
    explicit FakeScanner (const juce::String& body)
    {
        folder.getFile().createDirectory();
        script = folder.getFile().getChildFile ("fake-scanner.sh");
        script.replaceWithText ("#!/bin/sh\n" + body + "\n", false, false, "\n"); // Unix line ends: "#!/bin/sh\r" would not run
        script.setExecutePermission (true);
        previous = PluginManager::getInstance().getScannerExecutable();
        PluginManager::getInstance().setScannerExecutable (script);
    }
    ~FakeScanner() { PluginManager::getInstance().setScannerExecutable (previous); }

    juce::TemporaryFile folder;
    juce::File script, previous;
};
} // namespace

TEST_CASE ("A plugin that hangs while being scanned times out (issue #54)", "[hosting]")
{
    FakeScanner scanner ("sleep 30");
    const auto start = juce::Time::getMillisecondCounterHiRes();
    const auto result = PluginManager::getInstance().scanFile ("VST3", "/somewhere/Hangs.vst3", 500);
    const double elapsed = juce::Time::getMillisecondCounterHiRes() - start;
    CHECK (result.found.isEmpty());
    INFO (result.error);
    CHECK (result.error.contains ("timed out"));
    CHECK (elapsed < 5000.0);
}

TEST_CASE ("A missing plugin is looked for once, not on every edit (issue #54)", "[hosting]")
{
    registerCoreBuiltins();
    FakeScanner scanner ("echo x >> \"$(dirname \"$0\")/calls.txt\"\nexit 1");
    const auto calls = scanner.folder.getFile().getChildFile ("calls.txt");
    auto countCalls = [&] { return juce::StringArray::fromLines (calls.loadFileAsString().trim()).size(); };

    auto project = Project::createDefault();
    project->addChannel ("Gone", "plugin:VST3:/nowhere/Missing2.vst3:4242", nullptr);
    Engine engine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
    const int afterStart = countCalls();
    CHECK (afterStart == 1); // looked for once when the engine started
    for (int i = 0; i < 5; ++i)
    {
        project->setBpm (100.0 + i, nullptr); // any edit rebuilds the engine
        engine.rebuildNow();
    }
    CHECK (countCalls() == afterStart);
}
#endif

TEST_CASE ("Automation and MIDI learn reach the parameters of a hosted VST3 plugin (issue #54)", "[hosting][plugins]")
{
    const auto folder = dragonflyFolder();
    if (!folder.isDirectory())
        SKIP ("Dragonfly Reverb not downloaded");
    registerCoreBuiltins();
    auto& pm = PluginManager::getInstance();
    pm.setScannerExecutable (juce::File (SYNTRA_SCANNER_PATH));
    auto scan = pm.scanFile ("VST3", folder.getChildFile ("DragonflyRoomReverb.vst3").getFullPathName());
    REQUIRE (scan.found.size() >= 1);

    auto project = Project::createDefault();
    project->getInsert (1).setSlotProcessor (0, PluginManager::processorTypeFor (scan.found[0]), nullptr);
    Engine engine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
    auto* plugin = engine.getSlotProcessor (1, 0);
    REQUIRE (plugin != nullptr);

    // the plugin's parameters are hosted ones with stable IDs
    juce::AudioProcessorParameter* param = nullptr;
    for (auto* p : plugin->getParameters())
        if (dynamic_cast<juce::HostedAudioProcessorParameter*> (p) != nullptr && p->isAutomatable() && param == nullptr)
            param = p;
    REQUIRE (param != nullptr);
    const auto id = parameterIdOf (*param);
    CHECK (findParameter (*plugin, id) == param);
    const auto target = "insert:1/slot:0/param:" + id;

    // automation: a hold at 0.25 for the whole song
    auto automation = project->addAutomation (target, "Plugin param", nullptr);
    automation.addPoint (0, 0.25f, nullptr).setShape ("hold", nullptr);
    automation.addPoint (3840, 0.25f, nullptr);
    project->addClip ("automation", automation.getId(), 0, 0, 3840, nullptr);
    engine.rebuildNow();
    engine.setPlayMode (PlayMode::Song);
    engine.play();
    juce::AudioBuffer<float> out (2, 4800);
    engine.renderOffline (out);
    CHECK (std::abs (param->getValue() - 0.25f) < 0.02f);
    engine.stop();

    // MIDI learn: a controller moves the same parameter
    project->addControllerMapping ({}, 0, 20, target, nullptr);
    engine.rebuildNow();
    engine.receiveMidi (juce::MidiMessage::controllerEvent (1, 20, 127));
    engine.consumeControllers();
    CHECK (param->getValue() > 0.95f);
}
