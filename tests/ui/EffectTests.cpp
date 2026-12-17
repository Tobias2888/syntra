#include "engine/Engine.h"
#include "fx/Effects.h"
#include "ui/DemoProject.h"
#include "ui/EffectEditor.h"
#include "ui/EffectSpecs.h"
#include "ui/Localisation.h"
#include "ui/MixerView.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
constexpr int kInsert = 1;
const juce::ModifierKeys kLeft (juce::ModifierKeys::leftButtonModifier);

struct EffectFixture
{
    explicit EffectFixture (const juce::String& type)
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        registerCoreBuiltins();
        for (int i = 0; i < MixerInsert::kNumSlots; ++i)
        {
            project->getInsert (kInsert).clearSlot (i, nullptr);
        }
        project->getInsert (kInsert).setSlotProcessor (0, makeBuiltinProcessorType (type), nullptr);
    }
    ~EffectFixture() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    BuiltinProcessor& getProcessor() { return *dynamic_cast<BuiltinProcessor*> (engine.getSlotProcessor (kInsert, 0)); }
    Slot getSlot() { return project->getInsert (kInsert).getSlot (0); }

    SyntraLookAndFeel lookAndFeel;
    std::unique_ptr<Project> project = createDemoProject();
    Engine engine{project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512}};
    UiContext context{*project, engine};
};

juce::MouseEvent makeEvent (juce::Component& target, juce::Point<float> position, juce::Point<float> down, juce::ModifierKeys mods,
                            int clicks)
{
    const juce::Time now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            position,
            mods,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            &target,
            &target,
            now,
            down,
            now,
            clicks,
            position != down};
}

void drag (juce::Component& target, juce::Point<float> from, juce::Point<float> to)
{
    target.mouseDown (makeEvent (target, from, from, kLeft, 1));
    target.mouseDrag (makeEvent (target, to, from, kLeft, 1));
    target.mouseUp (makeEvent (target, to, from, kLeft, 1));
}

std::vector<juce::String> getEffectTypes()
{
    registerCoreBuiltins();
    std::vector<juce::String> types;
    for (const BuiltinInfo& info : getBuiltins())
    {
        if (info.kind == ProcessorKind::Effect)
        {
            types.push_back (info.typeId);
        }
    }

    return types;
}
} // namespace

TEST_CASE ("Every effect has a window with knobs, a picture, presets and German texts", "[ui][effects]")
{
    setLanguage (Language::German);
    for (const juce::String& type : getEffectTypes())
    {
        if (type.startsWith ("test"))
            continue;

        INFO (type);
        EffectFixture ui (type);
        EffectEditor editor (ui.context, kInsert, 0);
        const juce::Rectangle<int> size = editor.getPreferredSize();
        editor.setSize (size.getWidth(), size.getHeight());
        BuiltinProcessor& processor = ui.getProcessor();
        REQUIRE (editor.getDisplay() != nullptr);
        CHECK (editor.getDisplay()->getHeight() >= editor.getDisplay()->getPreferredHeight());
        CHECK (editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());

        const std::vector<SectionSpec> sections = getEffectSections (type);
        REQUIRE_FALSE (sections.empty());
        size_t numControls = 0;
        for (const SectionSpec& section : sections)
        {
            CHECK (juce::translate (section.title, juce::String()).isNotEmpty());
            numControls += section.controls.size();
            for (const ControlSpec& control : section.controls)
            {
                INFO (control.id << " " << control.label << " " << control.hint);
                CHECK (processor.getParameterState().getParameter (control.id) != nullptr);
                CHECK (editor.findControl (control.id) != nullptr);
                CHECK (juce::translate (control.label, juce::String()).isNotEmpty());
                CHECK (juce::translate (control.hint, juce::String()).isNotEmpty());
                const juce::AudioParameterChoice* choice =
                    dynamic_cast<juce::AudioParameterChoice*> (processor.getParameterState().getParameter (control.id));
                for (const juce::String& name : choice != nullptr ? choice->choices : juce::StringArray())
                {
                    INFO (name);
                    CHECK (juce::translate (name, juce::String()).isNotEmpty());
                }
            }
        }
        const size_t hidden = processor.getParameterState().getParameter ("sidechain") != nullptr ? 1 : 0;
        if (type != fx::ParametricEq::kTypeId)
        {
            CHECK (numControls + hidden == static_cast<size_t> (processor.getParameters().size()));
        }

        const std::vector<EffectPreset>& presets = getEffectPresets (type);
        REQUIRE (presets.size() > 2);
        for (size_t i = 0; i < presets.size(); ++i)
        {
            INFO (presets[i].name);
            CHECK (juce::translate (presets[i].name, juce::String()).isNotEmpty());
            for (const std::pair<juce::String, float>& value : presets[i].values)
            {
                INFO (value.first);
                const juce::RangedAudioParameter* parameter = processor.getParameterState().getParameter (value.first);
                REQUIRE (parameter != nullptr);
                CHECK (parameter->getNormalisableRange().getRange().getStart() <= value.second);
                CHECK (parameter->getNormalisableRange().getRange().getEnd() >= value.second);
            }
            applyEffectPreset (processor, presets[i]);
            CHECK (findMatchingPreset (processor, presets) == static_cast<int> (i));
        }
    }
    setLanguage (Language::English);
}

TEST_CASE ("Effect knobs and presets change the slot, can be undone and are stored in the project", "[ui][effects]")
{
    EffectFixture ui ("compressor");
    EffectEditor editor (ui.context, kInsert, 0);
    editor.setSize (560, 400);
    CHECK (editor.getShownPreset() == 0);
    juce::Component* control = editor.findControl ("threshold");
    REQUIRE (control != nullptr);
    juce::Component* knob = control->getChildComponent (0);
    const float before = getPlainValue (ui.getProcessor(), "threshold");
    const juce::Point<float> centre = knob->getLocalBounds().getCentre().toFloat();
    drag (*knob, centre, centre.translated (0.0f, -40.0f));
    const float edited = getPlainValue (ui.getProcessor(), "threshold");
    CHECK (edited > before);
    CHECK (ui.getSlot().getProcessorState().isNotEmpty());
    editor.refresh();
    CHECK (editor.getShownPreset() == -1);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (getPlainValue (ui.getProcessor(), "threshold") == Catch::Approx (before).margin (0.01));
    CHECK (ui.project->getUndoManager().redo());
    CHECK (getPlainValue (ui.getProcessor(), "threshold") == Catch::Approx (edited).margin (0.01));

    editor.loadPreset (2);
    CHECK (editor.getShownPreset() == 2);
    const std::unique_ptr<juce::AudioProcessor> copy = createProcessorForType (ui.getSlot().getProcessorType());
    REQUIRE (restoreProcessorState (*copy, ui.getSlot().getProcessorState()));
    CHECK (getPlainValue (*dynamic_cast<BuiltinProcessor*> (copy.get()), "attack") == Catch::Approx (30.0f).margin (0.01));
    CHECK (ui.project->getUndoManager().undo());
    CHECK (getPlainValue (ui.getProcessor(), "attack") == Catch::Approx (10.0f).margin (0.01));
}

TEST_CASE ("Dragging a point of the equaliser curve switches the band on and shapes the sound", "[ui][effects]")
{
    EffectFixture ui ("eq");
    EffectEditor editor (ui.context, kInsert, 0);
    editor.setSize (760, 420);
    ResponseDisplay* display = dynamic_cast<ResponseDisplay*> (editor.getDisplay());
    REQUIRE (display != nullptr);
    BuiltinProcessor& processor = ui.getProcessor();
    REQUIRE (juce::roundToInt (getPlainValue (processor, "b4_type")) == 0);

    drag (*display, display->getHandlePosition (3), display->getPosition (2000.0, 9.0));
    CHECK (juce::roundToInt (getPlainValue (processor, "b4_type")) == 1);
    CHECK (getPlainValue (processor, "b4_freq") == Catch::Approx (2000.0f).epsilon (0.02));
    CHECK (getPlainValue (processor, "b4_gain") == Catch::Approx (9.0f).margin (0.3));
    CHECK (editor.findControl ("b4_freq") != nullptr);
    CHECK (editor.findControl ("b1_freq") == nullptr);
    ui.engine.rebuildNow();
    juce::AudioBuffer<float> audio (2, 4800);
    ui.engine.renderOffline (audio);
    CHECK (dynamic_cast<fx::ParametricEq&> (processor).responseDb (2000.0) == Catch::Approx (9.0).margin (0.5));

    CHECK (ui.project->getUndoManager().undo());
    CHECK (juce::roundToInt (getPlainValue (processor, "b4_type")) == 0);

    const juce::Point<float> empty = display->getPosition (350.0, -12.0);
    display->mouseDoubleClick (makeEvent (*display, empty, empty, kLeft, 2));
    CHECK (juce::roundToInt (getPlainValue (processor, "b3_type")) == 1);
    CHECK (getPlainValue (processor, "b3_gain") == Catch::Approx (-12.0f).margin (0.3));
    const juce::Point<float> point = display->getHandlePosition (2);
    display->mouseDoubleClick (makeEvent (*display, point, point, kLeft, 2));
    CHECK (juce::roundToInt (getPlainValue (processor, "b3_type")) == 0);
}

TEST_CASE ("A compressor can react to another mixer track", "[ui][effects]")
{
    EffectFixture ui ("compressor");
    EffectEditor editor (ui.context, kInsert, 0);
    CHECK (editor.getSidechainSource() == -1);

    editor.setSidechainSource (3);
    CHECK (editor.getSidechainSource() == 3);
    CHECK (getPlainValue (ui.getProcessor(), "sidechain") > 0.5f);
    const std::vector<Route> routes = ui.project->getInsert (3).getRoutes();
    REQUIRE_FALSE (routes.empty());
    CHECK (routes.back().isSidechain());
    CHECK (routes.back().getTargetInsert() == kInsert);

    editor.setSidechainSource (4);
    CHECK (editor.getSidechainSource() == 4);
    editor.setSidechainSource (-1);
    CHECK (editor.getSidechainSource() == -1);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (editor.getSidechainSource() == 4);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (editor.getSidechainSource() == 3);
    CHECK (ui.project->getUndoManager().undo());
    CHECK (editor.getSidechainSource() == -1);
}

TEST_CASE ("Clicking a used effect slot opens the effect", "[ui][effects][mixer]")
{
    EffectFixture ui ("reverb");
    std::vector<std::pair<int, int>> opened;
    ui.context.openEffect = [&opened] (int insert, int slot) { opened.emplace_back (insert, slot); };
    ui.context.selectInsert (kInsert);
    MixerView mixer (ui.context);
    mixer.setSize (1200, 320);
    mixer.setVisible (true);
    const juce::Point<int> firstSlot (mixer.getWidth() - 100, 65);
    juce::Component* slots = mixer.getComponentAt (firstSlot);
    REQUIRE (slots != nullptr);
    const juce::Point<float> position = slots->getLocalPoint (&mixer, firstSlot).toFloat();
    slots->mouseDown (makeEvent (*slots, position, position, kLeft, 1));
    REQUIRE (opened.size() == 1);
    CHECK (opened.front() == std::pair<int, int> (kInsert, 0));
}
