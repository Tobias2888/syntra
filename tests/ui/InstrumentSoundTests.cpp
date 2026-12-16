#include "../instruments/TestSoundFont.h"
#include "engine/BuiltinProcessor.h"
#include "engine/Engine.h"
#include "instruments/Instruments.h"
#include "instruments/SampledInstrument.h"
#include "ui/DemoProject.h"
#include "ui/InstrumentSounds.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
struct SoundFixture
{
    SoundFixture()
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        context.showMessage = [this] (const juce::MessageBoxOptions&, std::function<void (int)>) { ++numQuestions; };
    }

    SampledInstrument* getInstrument (const Channel& channel)
    {
        return dynamic_cast<SampledInstrument*> (engine.getChannelProcessor (channel.getId()));
    }

    std::unique_ptr<Project> project = createDemoProject();
    Engine engine{project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512}};
    UiContext context{*project, engine};
    int numQuestions = 0;
};

Asset findAsset (const juce::String& name)
{
    for (const InstrumentAsset& instrument : getInstrumentAssets())
    {
        if (instrument.asset.name == name)
            return instrument.asset;
    }
    return {};
}
} // namespace

TEST_CASE ("A dragged instrument becomes a channel with its name and sound", "[ui][instruments]")
{
    const TestSoundFont font;
    SoundFixture fixture;
    const std::optional<Asset> dragged = Asset::fromDescription (findAsset ("Violin").toDescription());
    REQUIRE (dragged.has_value());
    const Channel channel = addAssetChannel (fixture.context, *dragged, fixture.context.beginEdit ("Add"));
    CHECK (channel.getName() == "Violin");
    SampledInstrument* instrument = fixture.getInstrument (channel);
    REQUIRE (instrument != nullptr);
    CHECK (instrument->getPresetName() == "Violin");
    CHECK (instrument->isLoaded());
    CHECK (fixture.numQuestions == 0);

    replaceChannelAsset (fixture.context, channel, findAsset ("Grand Piano"), fixture.context.beginEdit ("Replace"));
    CHECK (channel.getName() == "Grand Piano");
    CHECK (instrument->getPresetName() == "Grand Piano");
}

TEST_CASE ("Instruments without sounds offer the download and load afterwards", "[ui][instruments]")
{
    const juce::TemporaryFile missing (".sf2");
    SoundLibrary::getInstance().setFile (missing.getFile());
    SoundFixture fixture;
    const Channel channel = addAssetChannel (fixture.context, findAsset ("Grand Piano"), nullptr);
    CHECK (fixture.numQuestions == 1);
    playInstrument (fixture.context, findAsset ("Grand Piano"));
    CHECK (fixture.numQuestions == 2);
    SampledInstrument* instrument = fixture.getInstrument (channel);
    REQUIRE (instrument != nullptr);
    CHECK_FALSE (instrument->isLoaded());

    const TestSoundFont font;
    reloadInstruments (fixture.context);
    CHECK (instrument->isLoaded());
}

TEST_CASE ("Clicking an instrument plays a short preview", "[ui][instruments]")
{
    const TestSoundFont font;
    SampledInstrument instrument;
    const juce::AudioBuffer<float> audio = renderInstrumentPreview (instrument, {0, 0}, 48000.0);
    CHECK (audio.getMagnitude (0, 14000) > 0.02f);
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) < 1.0f);
    CHECK (audio.getMagnitude (audio.getNumSamples() - 100, 100) < 0.01f);
}

TEST_CASE ("The rack menu lists every instrument in groups", "[ui][instruments]")
{
    juce::PopupMenu menu;
    addInstrumentMenus (menu, [] (const Asset&) {});
    size_t count = 0;
    for (juce::PopupMenu::MenuItemIterator iterator (menu, true); iterator.next();)
    {
        count += iterator.getItem().action != nullptr ? 1 : 0;
    }
    CHECK (count == SoundLibrary::getEntries().size());
    CHECK (menu.getNumItems() < 20);
}
