// PLAN §10: a real instrument plugin (Surge XT, GPL-3) as VST3 and CLAP: it plays notes and its state survives a
// save/load round trip. CI downloads it with scripts/fetch_content.py (Linux); elsewhere the test is skipped.
#include "engine/BuiltinProcessor.h"
#include "engine/Engine.h"
#include "engine/ProcessorRegistry.h"
#include "hosting/PluginManager.h"
#include "io/ProjectFile.h"
#include "io/Render.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
juce::File surgeFolder() { return juce::File (SYNTRA_SOURCE_DIR).getChildFile ("content/cache/surge-xt/extracted"); }
} // namespace

TEST_CASE ("Surge XT plays notes as VST3 and CLAP and keeps its state", "[hosting][plugins][surge]")
{
    if (!surgeFolder().getChildFile ("Surge XT.vst3").isDirectory())
        SKIP ("Surge XT not downloaded (python3 scripts/fetch_content.py fetch surge-xt, then extract)");
    registerCoreBuiltins();
    auto& pm = PluginManager::getInstance();
    pm.setScannerExecutable (juce::File (SYNTRA_SCANNER_PATH));

    for (auto [format, file] : {std::pair<juce::String, juce::String>{"VST3", "Surge XT.vst3"}, {"CLAP", "Surge XT.clap"}})
    {
        INFO (format);
        auto scan = pm.scanFile (format, surgeFolder().getChildFile (file).getFullPathName());
        INFO (scan.error);
        REQUIRE (scan.found.size() >= 1);
        const auto type = PluginManager::processorTypeFor (scan.found[0]);

        auto project = Project::createDefault();
        project->setBpm (120.0, nullptr);
        auto ch = project->addChannel ("Surge", type, nullptr);
        auto pattern = project->getCurrentPattern();
        pattern.setLengthTicks (1920, nullptr);
        pattern.getNoteList (ch.getId(), true, nullptr).addNote (0, 960, 60, 0.9f, nullptr);

        // it makes sound
        io::RenderOptions options;
        options.mode = PlayMode::Pattern;
        options.tailSeconds = 0.5;
        juce::AudioBuffer<float> audio;
        REQUIRE (io::renderToBuffer (*project, options, audio).wasOk());
        const auto stats = io::analyse (audio, options.sampleRate);
        CHECK_FALSE (stats.silent);
        CHECK (stats.peakDb() > -40.0f);

        // a changed parameter survives saving and loading
        Engine engine (project->getState(), project->getUndoManager(), {false, 48000.0, 512});
        auto* plugin = engine.getChannelProcessor (ch.getId());
        REQUIRE (plugin != nullptr);
        juce::AudioProcessorParameter* param = nullptr;
        for (auto* p : plugin->getParameters())
            if (param == nullptr && p->isAutomatable() && !p->isDiscrete() && p->getName (64).containsIgnoreCase ("volume"))
                param = p;
        if (param == nullptr)
            for (auto* p : plugin->getParameters())
                if (param == nullptr && p->isAutomatable() && !p->isDiscrete())
                    param = p;
        REQUIRE (param != nullptr);
        const auto id = parameterIdOf (*param);
        const float wanted = param->getValue() > 0.5f ? 0.2f : 0.8f;
        param->setValueNotifyingHost (wanted);

        juce::TemporaryFile saved (".snt");
        REQUIRE (io::saveProject (*project, saved.getFile(), &engine).wasOk());
        juce::String error;
        auto loaded = io::loadProject (saved.getFile(), error);
        REQUIRE (loaded != nullptr);
        Engine engine2 (loaded->getState(), loaded->getUndoManager(), {false, 48000.0, 512});
        auto* reloaded = engine2.getChannelProcessor (ch.getId());
        REQUIRE (reloaded != nullptr);
        auto* again = findParameter (*reloaded, id);
        REQUIRE (again != nullptr);
        CHECK (std::abs (again->getValue() - wanted) < 0.01f);
    }
}
