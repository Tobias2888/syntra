#include "engine/Engine.h"
#include "fx/Effects.h"
#include "instruments/Instruments.h"
#include "instruments/Sampler.h"
#include "ui/AutomationProperties.h"
#include "ui/DemoProject.h"
#include "ui/Localisation.h"
#include "ui/MixerView.h"
#include "ui/PlaylistView.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
const juce::ModifierKeys kLeft (juce::ModifierKeys::leftButtonModifier);
const juce::ModifierKeys kRight (juce::ModifierKeys::rightButtonModifier);

juce::MouseEvent makeEvent (juce::Component& target, juce::Point<float> position, juce::Point<float> down, juce::ModifierKeys mods)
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
            1,
            position != down};
}

void drag (juce::Component& target, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = kLeft)
{
    target.mouseDown (makeEvent (target, from, from, mods));
    target.mouseDrag (makeEvent (target, to, from, mods));
    target.mouseUp (makeEvent (target, to, from, mods));
}

struct AutomationFixture
{
    AutomationFixture()
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        registerCoreBuiltins();
        registerInstrumentBuiltins();
    }
    ~AutomationFixture() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }

    TransportState playAt (juce::int64 tick) const
    {
        TransportState transport;
        transport.playing = true;
        transport.mode = PlayMode::Song;
        transport.tick = tick;
        return transport;
    }

    SyntraLookAndFeel lookAndFeel;
    std::unique_ptr<Project> project = createDemoProject();
    Engine engine{project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512}};
    UiContext context{*project, engine};
};

struct PlaylistFixture : AutomationFixture
{
    PlaylistFixture() : playlist (context)
    {
        playlist.setVisible (true);
        playlist.setSize (900, 500);
        automation = project->addAutomation ("insert:1/volume", "Curve", nullptr);
        automation.addPoint (0, 0.0f, nullptr);
        automation.addPoint (kPpq * 16, 1.0f, nullptr);
        clip = project->addClip ("automation", automation.getId(), 6, kPpq * 4, kPpq * 16, nullptr);
        canvas = playlist.getComponentAt (500, 300);
    }

    float xOf (juce::int64 tick) const { return 112.0f + static_cast<float> (tick) * 0.0125f; }
    float yOf (float value) const { return 22.0f + 48.0f * 6.0f + 44.0f - value * 27.0f; }

    PlaylistView playlist;
    Automation automation;
    Clip clip;
    juce::Component* canvas = nullptr;
};
} // namespace

TEST_CASE ("Automating a knob adds a curve at its current value", "[ui][automation]")
{
    AutomationFixture ui;
    const juce::String channelId = ui.project->getChannels().front().getId();
    const std::vector<juce::String> targets{"tempo", "master/volume", createChannelTarget (channelId, "volume"),
                                            createChannelTarget (channelId, "pan"), createInsertTarget (2, "volume")};
    for (const juce::String& target : targets)
    {
        INFO (target);
        const float value = getTargetValue (ui.context, target);
        const Clip clip = createAutomationClip (ui.context, target);
        const Automation automation = ui.project->findAutomation (clip.getRefId());
        REQUIRE (automation.getPoints().size() == 2);
        CHECK (automation.getTarget() == target);
        CHECK (automation.getPoints()[0].getValue() == Catch::Approx (value));
        CHECK (automation.getPoints()[1].getTick() == clip.getLength());
        CHECK (findPlacedAutomation (*ui.project, target) == automation);
        CHECK (automation.getName().isNotEmpty());
        for (const Clip& other : ui.project->getClips())
        {
            const bool overlaps = other != clip && other.getTrack() == clip.getTrack() &&
                                  other.getStart() < clip.getStart() + clip.getLength() &&
                                  clip.getStart() < other.getStart() + other.getLength();
            CHECK_FALSE (overlaps);
        }
    }
    CHECK (formatTargetValue (ui.context, "tempo", getTargetValue (ui.context, "tempo")) ==
           juce::String (ui.project->getBpm(), 1) + " BPM");

    const size_t count = ui.project->getClips().size();
    ui.project->getUndoManager().undo();
    CHECK (ui.project->getClips().size() == count - 1);
}

TEST_CASE ("Automation of an effect shows its name and real values", "[ui][automation]")
{
    AutomationFixture ui;
    ui.project->getInsert (1).setSlotProcessor (0, makeBuiltinProcessorType (fx::ParametricEq::kTypeId), nullptr);
    const juce::String target = createSlotTarget (1, 0) + "/param:output";
    CHECK (describeTarget (ui.context, target).startsWith (ui.project->getInsert (1).getName() + ": "));
    CHECK (formatTargetValue (ui.context, target, 0.5f).containsIgnoreCase ("dB"));
    CHECK (getTargetValue (ui.context, target) == Catch::Approx (0.5f));
}

TEST_CASE ("Ready-made curves stay inside the clip", "[ui][automation]")
{
    AutomationFixture ui;
    Automation automation = ui.project->addAutomation ("insert:1/pan", "Curve", nullptr);
    const juce::Range<juce::int64> range (kPpq, kPpq * 9 + 100);
    for (const AutomationShapeInfo& info : getAutomationShapes())
    {
        INFO (info.name);
        applyAutomationShape (ui.context, automation, range, info.shape, nullptr);
        const std::vector<AutomationPoint> points = automation.getPoints();
        REQUIRE (points.size() >= 2);
        CHECK (points.front().getTick() == range.getStart());
        CHECK (points.back().getTick() == range.getEnd());
        CHECK (std::is_sorted (points.begin(), points.end(),
                               [] (const AutomationPoint& a, const AutomationPoint& b) { return a.getTick() < b.getTick(); }));
    }
}

TEST_CASE ("Ready-made tempo curves stay near the song tempo", "[ui][automation][tempo]")
{
    AutomationFixture ui;
    ui.project->setBpm (120.0, nullptr);
    Automation automation = ui.project->addAutomation ("tempo", "Tempo", nullptr);
    const juce::int64 bar = ui.context.getBarTicks();
    const juce::Range<juce::int64> range (0, bar * 8);
    for (const AutomationShapeInfo& info : getAutomationShapes ("tempo"))
    {
        INFO (info.name);
        applyAutomationShape (ui.context, automation, range, info.shape, nullptr);
        const std::vector<AutomationPoint> points = automation.getPoints();
        REQUIRE (points.size() >= 2);
        CHECK (points.front().getTick() == range.getStart());
        CHECK (points.back().getTick() == range.getEnd());
        for (const AutomationPoint& point : points)
        {
            CHECK (automationToBpm (point.getValue()) >= 59.9);
            CHECK (automationToBpm (point.getValue()) <= 120.1);
        }
    }

    applyAutomationShape (ui.context, automation, range, AutomationShape::EaseIntoSecondBars, nullptr);
    const AutomationShapeCurve curve (automation);
    CHECK (automationToBpm (curve.getValue (static_cast<double> (bar * 2))) == Catch::Approx (60.0).margin (0.1));
    CHECK (automationToBpm (curve.getValue (static_cast<double> (bar * 3))) == Catch::Approx (120.0).margin (0.1));
    CHECK (automationToBpm (curve.getValue (static_cast<double> (bar * 4))) == Catch::Approx (60.0).margin (0.1));
    CHECK (automationToBpm (curve.getValue (static_cast<double> (bar * 8))) == Catch::Approx (120.0).margin (0.1));
}

TEST_CASE ("The tempo curve opens once and uses the height of the clip", "[ui][automation][tempo]")
{
    AutomationFixture ui;
    ui.project->setBpm (120.0, nullptr);
    juce::String shown;
    ui.context.showAutomation = [&shown] (const juce::String& id) { shown = id; };
    const size_t count = ui.project->getClips().size();
    openAutomation (ui.context, "tempo");
    const Automation automation = findPlacedAutomation (*ui.project, "tempo");
    REQUIRE (automation.isValid());
    CHECK (shown == automation.getId());
    openAutomation (ui.context, "tempo");
    CHECK (ui.project->getClips().size() == count + 1);

    Clip clip;
    for (const Clip& candidate : ui.project->getClips())
    {
        if (candidate.getRefId() == automation.getId())
        {
            clip = candidate;
        }
    }
    AutomationProperties window (ui.context, clip);
    const AutomationCurve::View view = window.getView();
    CHECK (view.getY (getTargetValue (ui.context, "tempo")) < view.area.getY() + view.area.getHeight() * 0.25f);

    const float from = automation.getPoints().front().getValue();
    const juce::Point<float> first (view.getX (0), view.getY (from));
    const float target = from * 0.5f;
    drag (window.getCanvas(), first, {first.x, view.getY (target)});
    CHECK (automation.getPoints().front().getValue() == Catch::Approx (target).margin (0.005));
}

TEST_CASE ("The tempo button of the playlist adds one tempo curve", "[ui][automation][tempo][playlist]")
{
    PlaylistFixture ui;
    const size_t count = ui.project->getClips().size();
    ui.playlist.showTempo();
    CHECK (findPlacedAutomation (*ui.project, "tempo").isValid());
    ui.playlist.showTempo();
    CHECK (ui.project->getClips().size() == count + 1);
}

TEST_CASE ("The drawn curve is the one the engine plays", "[ui][automation]")
{
    AutomationFixture ui;
    Automation automation = ui.project->addAutomation ("insert:1/volume", "Curve", nullptr);
    automation.addPoint (0, 0.1f, nullptr).setTension (0.6f, nullptr);
    automation.addPoint (kPpq * 2, 0.9f, nullptr).setShape ("smooth", nullptr);
    automation.addPoint (kPpq * 4, 0.3f, nullptr).setShape ("hold", nullptr);
    automation.addPoint (kPpq * 6, 0.7f, nullptr);
    Clip clip = ui.project->addClip ("automation", automation.getId(), 6, 0, kPpq * 4, nullptr);
    clip.setOffset (kPpq * 2, nullptr);
    const AutomationLane lane = compileAutomation (automation, ui.project->getClips());
    const AutomationShapeCurve curve (automation);
    for (juce::int64 tick = 0; tick < kPpq * 4; tick += 97)
    {
        INFO (tick);
        float played = -1.0f;
        REQUIRE (lane.valueAt (static_cast<double> (tick), played));
        CHECK (curve.getValue (static_cast<double> (tick + kPpq * 2)) == Catch::Approx (played).margin (0.002));
    }
}

TEST_CASE ("Points of a curve can be edited in the playlist", "[ui][automation][playlist]")
{
    PlaylistFixture ui;
    REQUIRE (ui.canvas != nullptr);

    SECTION ("a right click adds a point and dragging moves it")
    {
        drag (*ui.canvas, {ui.xOf (kPpq * 12), ui.yOf (0.2f)}, {ui.xOf (kPpq * 13), ui.yOf (0.8f)}, kRight);
        const std::vector<AutomationPoint> points = ui.automation.getPoints();
        REQUIRE (points.size() == 3);
        CHECK (points[1].getTick() == kPpq * 9);
        CHECK (points[1].getValue() == Catch::Approx (0.8f).margin (0.06));
        ui.project->getUndoManager().undo();
        CHECK (ui.automation.getPoints().size() == 2);
    }
    SECTION ("a point cannot pass its neighbour")
    {
        ui.automation.addPoint (kPpq * 8, 0.5f, nullptr);
        drag (*ui.canvas, {ui.xOf (kPpq * 12), ui.yOf (0.5f)}, {ui.xOf (kPpq * 30), ui.yOf (0.5f)});
        CHECK (ui.automation.getPoints()[1].getTick() == kPpq * 16);
        CHECK (ui.clip.getStart() == kPpq * 4);
    }
    SECTION ("the ring bends the line")
    {
        drag (*ui.canvas, {ui.xOf (kPpq * 12), ui.yOf (0.5f)}, {ui.xOf (kPpq * 12), ui.yOf (0.2f)});
        CHECK (ui.automation.getPoints().front().getTension() > 0.1f);
        CHECK (AutomationShapeCurve (ui.automation).getValue (static_cast<double> (kPpq * 8)) == Catch::Approx (0.2f).margin (0.06));
    }
    SECTION ("dragging elsewhere still moves the clip")
    {
        drag (*ui.canvas, {ui.xOf (kPpq * 16), ui.yOf (0.1f)}, {ui.xOf (kPpq * 20), ui.yOf (0.1f)});
        CHECK (ui.automation.getPoints().size() == 2);
        CHECK (ui.clip.getStart() == kPpq * 8);
    }
    SECTION ("the left edge cuts the start")
    {
        drag (*ui.canvas, {ui.xOf (kPpq * 4) + 2.0f, ui.yOf (1.0f) - 10.0f}, {ui.xOf (kPpq * 8) + 2.0f, ui.yOf (1.0f) - 10.0f});
        CHECK (ui.clip.getStart() == kPpq * 8);
        CHECK (ui.clip.getOffset() == kPpq * 4);
        CHECK (ui.clip.getLength() == kPpq * 12);
    }
}

TEST_CASE ("The automation window adds points where you click", "[ui][automation]")
{
    PlaylistFixture ui;
    AutomationProperties window (ui.context, ui.clip);
    const AutomationCurve::View view = window.getView();
    const juce::Point<float> spot (view.getX (kPpq * 4), view.getY (0.75f));
    drag (window.getCanvas(), spot, spot);
    REQUIRE (ui.automation.getPoints().size() == 3);
    CHECK (ui.automation.getPoints()[1].getTick() == kPpq * 4);
    CHECK (ui.automation.getPoints()[1].getValue() == Catch::Approx (0.75f).margin (0.01));
    CHECK (window.createComponentSnapshot (window.getLocalBounds(), true, 1.0f, juce::SoftwareImageType()).isValid());
}

TEST_CASE ("Faders show the automated value while the song plays", "[ui][automation]")
{
    PlaylistFixture ui;
    AutomationFollower& follower = ui.context.automation;
    follower.update (ui.playAt (kPpq * 12));
    REQUIRE (follower.getValue ("insert:1/volume").has_value());
    CHECK (*follower.getValue ("insert:1/volume") == Catch::Approx (0.5f).margin (0.001));
    CHECK_FALSE (follower.getValue ("insert:2/volume").has_value());

    ParameterSlider slider (ui.context, "Pan", juce::Slider::LinearVertical, {-1.0, 1.0}, 0.0);
    showAutomatedValue (ui.context, slider, "insert:1/volume", 0.9f);
    CHECK (slider.getValue() == Catch::Approx (0.0).margin (0.001));

    ui.automation.getPoints()[0].setValue (1.0f, nullptr);
    follower.update (ui.playAt (kPpq * 12));
    CHECK (*follower.getValue ("insert:1/volume") == Catch::Approx (1.0f));

    TransportState stopped = ui.playAt (kPpq * 12);
    stopped.playing = false;
    follower.update (stopped);
    showAutomatedValue (ui.context, slider, "insert:1/volume", 0.9f);
    CHECK (slider.getValue() == Catch::Approx (0.9));
}

TEST_CASE ("Alt+click resets a knob", "[ui][automation]")
{
    AutomationFixture ui;
    Knob knob (ui.context, "Knob", {0.0, 1.0}, 0.25);
    knob.setSize (40, 40);
    knob.setValue (0.9, juce::dontSendNotification);
    const juce::ModifierKeys mods (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    drag (knob, {20.0f, 20.0f}, {20.0f, 5.0f}, mods);
    CHECK (knob.getValue() == Catch::Approx (0.25));
}

TEST_CASE ("Samplers and synths read automated parameters", "[instruments][automation]")
{
    registerInstrumentBuiltins();
    Sampler sampler;
    sampler.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> sound (1, 48000);
    for (int i = 0; i < sound.getNumSamples(); ++i)
    {
        sound.setSample (0, i, 0.5f);
    }
    const juce::TemporaryFile file (".wav");
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = file.getFile().createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (
            stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples());
    }
    REQUIRE (sampler.loadFile (file.getFile()));

    const std::function<float (float)> play = [&sampler] (float gain)
    {
        sampler.reset();
        sampler.paramRef ("gain").setFromAutomation (gain);
        juce::AudioBuffer<float> output (2, 512);
        output.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        sampler.processBlock (output, midi);
        return output.getMagnitude (0, 512);
    };
    const float quiet = play (0.1f);
    const float loud = play (0.9f);
    CHECK (loud > quiet * 1.5f);
}
