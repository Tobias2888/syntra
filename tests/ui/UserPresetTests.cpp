#include "engine/Engine.h"
#include "instruments/Instruments.h"
#include "ui/DemoProject.h"
#include "ui/EffectEditor.h"
#include "ui/InstrumentPanel.h"
#include "ui/SyntraLookAndFeel.h"
#include "ui/UserPresets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
const juce::String kDistortion = makeBuiltinProcessorType ("distortion");
const juce::String kReverb = makeBuiltinProcessorType ("reverb");

struct PresetFixture
{
    PresetFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        setPresetFolder (folder);
    }
    ~PresetFixture()
    {
        setPresetFolder ({});
        folder.deleteRecursively();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    juce::AudioProcessorParameter& getParameter (int insert, int slot)
    {
        return *engine.getSlotProcessor (insert, slot)->getParameters().getFirst();
    }

    void clear (int insert)
    {
        for (int i = 0; i < MixerInsert::kNumSlots; ++i)
        {
            project->getInsert (insert).clearSlot (i, nullptr);
        }
    }

    static std::unique_ptr<Project> createProject()
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        return createDemoProject();
    }

    SyntraLookAndFeel lookAndFeel;
    juce::File folder =
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("syntra-presets-" + juce::Uuid().toString());
    std::unique_ptr<Project> project = createProject();
    Engine engine{project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512}};
    UiContext context{*project, engine};
};
} // namespace

TEST_CASE ("Own presets are files that never replace each other", "[ui][presets]")
{
    const PresetFixture fixture;
    const juce::String kind = "plugin:VST3:/some/where/Very Long.vst3:1234";
    juce::XmlElement preset ("PROCESSOR");
    CHECK (saveUserPreset (kind, "Bass 10", preset));
    CHECK (saveUserPreset (kind, "Bass 9", preset));
    CHECK_FALSE (saveUserPreset (kind, " / ", preset));
    CHECK (getUserPresets (kind) == juce::StringArray{"Bass 9", "Bass 10"});
    CHECK (getUserPresets ("plugin:VST3:/elsewhere/Very Long.vst3:99").isEmpty());
    CHECK (findFreePresetName (kind, "Bass 9") == "Bass 9 2");
    CHECK (findFreePresetName (kind, "../x").containsNonWhitespaceChars());
    CHECK (saveUserPreset (kind, "../../outside", preset));
    CHECK (fixture.folder.findChildFiles (juce::File::findFiles, true, "*outside*").size() == 1);
    CHECK (deleteUserPreset (kind, "Bass 9"));
    CHECK (loadUserPreset (kind, "Bass 9") == nullptr);
}

TEST_CASE ("An effect's own preset brings its settings back in one undo step", "[ui][presets]")
{
    PresetFixture fixture;
    fixture.clear (1);
    fixture.project->getInsert (1).setSlotProcessor (0, kDistortion, nullptr);
    EffectEditor editor (fixture.context, 1, 0);
    fixture.getParameter (1, 0).setValueNotifyingHost (0.9f);
    const float loud = fixture.getParameter (1, 0).getValue();
    editor.getOwnPresets().save ("Loud");
    fixture.getParameter (1, 0).setValueNotifyingHost (0.2f);
    const float quiet = fixture.getParameter (1, 0).getValue();

    editor.getOwnPresets().load ("Loud");
    REQUIRE (quiet < loud);
    CHECK (fixture.getParameter (1, 0).getValue() == Catch::Approx (loud));
    fixture.project->getUndoManager().undo();
    CHECK (fixture.getParameter (1, 0).getValue() == Catch::Approx (quiet).margin (0.001));
    CHECK (editor.getOwnPresets().createMenu().getNumItems() == 4);
}

TEST_CASE ("A preset of another effect is refused", "[ui][presets]")
{
    PresetFixture fixture;
    fixture.clear (1);
    fixture.project->getInsert (1).setSlotProcessor (0, kDistortion, nullptr);
    fixture.project->getInsert (1).setSlotProcessor (1, kReverb, nullptr);
    const std::unique_ptr<juce::XmlElement> reverb = captureProcessor (fixture.context, {{}, 1, 1});
    REQUIRE (reverb != nullptr);
    const juce::String before = encodeProcessorState (*fixture.engine.getSlotProcessor (1, 0));
    applyProcessor (fixture.context, {{}, 1, 0}, *reverb);
    CHECK (encodeProcessorState (*fixture.engine.getSlotProcessor (1, 0)) == before);
}

TEST_CASE ("Instruments have own presets too", "[ui][presets]")
{
    PresetFixture fixture;
    const Channel channel = fixture.project->addChannel ("Lead", makeBuiltinProcessorType ("synth"), nullptr);
    fixture.context.selectChannel (channel.getId());
    InstrumentPanel panel (fixture.context);
    juce::AudioProcessor* synth = fixture.engine.getChannelProcessor (channel.getId());
    REQUIRE (synth != nullptr);
    CHECK (panel.getOwnPresets().getButton().isVisible());
    const juce::String saved = encodeProcessorState (*synth);
    panel.getOwnPresets().save ("Mine");
    panel.loadPreset (3);
    REQUIRE (encodeProcessorState (*synth) != saved);
    panel.getOwnPresets().load ("Mine");
    CHECK (encodeProcessorState (*synth) == saved);
}

TEST_CASE ("A mixer track preset brings all effects, volume and panning", "[ui][presets]")
{
    PresetFixture fixture;
    fixture.clear (1);
    fixture.clear (2);
    MixerInsert source = fixture.project->getInsert (1);
    source.setSlotProcessor (0, kDistortion, nullptr);
    Slot reverb = source.setSlotProcessor (4, kReverb, nullptr);
    reverb.setMix (0.3f, nullptr);
    reverb.setBypassed (true, nullptr);
    source.setVolume (0.5f, nullptr);
    source.setPan (-0.4f, nullptr);
    fixture.getParameter (1, 0).setValueNotifyingHost (0.9f);
    const float loud = fixture.getParameter (1, 0).getValue();
    const std::unique_ptr<juce::XmlElement> preset = captureTrack (fixture.context, 1);
    REQUIRE (preset != nullptr);

    MixerInsert target = fixture.project->getInsert (2);
    target.setSlotProcessor (0, kDistortion, nullptr);
    target.setSlotProcessor (7, kReverb, nullptr);
    fixture.getParameter (2, 0).setValueNotifyingHost (0.25f);
    const float before = fixture.getParameter (2, 0).getValue();
    const juce::String name = target.getName();

    REQUIRE (before < loud);
    applyTrack (fixture.context, 2, *preset);
    fixture.engine.rebuildNow();
    CHECK (target.getName() == name);
    CHECK (target.getSlots().size() == 2);
    CHECK (target.getSlot (4).getMix() == Catch::Approx (0.3f));
    CHECK (target.getSlot (4).isBypassed());
    CHECK (target.getVolume() == Catch::Approx (0.5f));
    CHECK (target.getPan() == Catch::Approx (-0.4f));
    CHECK (fixture.getParameter (2, 0).getValue() == Catch::Approx (loud));

    fixture.project->getUndoManager().undo();
    fixture.engine.rebuildNow();
    CHECK (target.getSlot (7).isValid());
    CHECK_FALSE (target.getSlot (4).isValid());
    CHECK (fixture.getParameter (2, 0).getValue() == Catch::Approx (before).margin (0.02));
}
