#include "engine/Engine.h"
#include "instruments/Instruments.h"
#include "instruments/PlayHelper.h"
#include "io/ProjectFile.h"
#include "ui/DemoProject.h"
#include "ui/InstrumentPanel.h"
#include "ui/SyntraLookAndFeel.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <map>

using namespace syntra;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kBeat = 24000;
constexpr size_t kReservedBytes = 40960;

struct PlayedNote
{
    int key = 0;
    int start = 0;
    int end = -1;
    int velocity = 0;
};

class FakeHead final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

struct HelperFixture
{
    HelperFixture()
    {
        helper.setPlayHead (&head);
        helper.prepareToPlay (kRate, 512);
    }

    void set (const char* id, float value)
    {
        juce::RangedAudioParameter* parameter = helper.getParameterState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    std::vector<PlayedNote> play (const std::vector<PlayedNote>& input, int numSamples, int blockSize = 512)
    {
        std::vector<PlayedNote> notes;
        for (int start = 0; start < numSamples; start += blockSize)
        {
            head.info.setIsPlaying (isPlaying);
            head.info.setBpm (120.0);
            head.info.setPpqPosition (static_cast<double> (start) / kBeat);
            juce::MidiBuffer midi;
            midi.ensureSize (kReservedBytes);
            for (const PlayedNote& note : input)
            {
                if (note.end >= start && note.end < start + blockSize)
                {
                    midi.addEvent (juce::MidiMessage::noteOff (1, note.key), note.end - start);
                }
            }
            for (const PlayedNote& note : input)
            {
                if (note.start >= start && note.start < start + blockSize)
                {
                    midi.addEvent (juce::MidiMessage::noteOn (1, note.key, static_cast<juce::uint8> (100)), note.start - start);
                }
            }
            juce::AudioBuffer<float> audio (2, blockSize);
            helper.processBlock (audio, midi);
            for (const juce::MidiMessageMetadata metadata : midi)
            {
                const juce::MidiMessage message = metadata.getMessage();
                if (message.isNoteOn())
                {
                    notes.push_back ({message.getNoteNumber(), start + metadata.samplePosition, -1, message.getVelocity()});
                }
                if (message.isNoteOff())
                {
                    for (PlayedNote& note : notes)
                    {
                        note.end = note.key == message.getNoteNumber() && note.end < 0 ? start + metadata.samplePosition : note.end;
                    }
                }
            }
        }
        return notes;
    }

    PlayHelper helper;
    FakeHead head;
    bool isPlaying = true;
};

std::vector<int> getKeys (const std::vector<PlayedNote>& notes)
{
    std::vector<int> keys;
    for (const PlayedNote& note : notes)
    {
        keys.push_back (note.key);
    }
    return keys;
}
} // namespace

TEST_CASE ("The play helper passes notes through when it is off", "[instruments][playhelper]")
{
    HelperFixture fixture;
    const std::vector<PlayedNote> notes = fixture.play ({{60, 100, 5000}, {60, 5000, 9000}}, 12000);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].start == 100);
    CHECK (notes[0].end == 5000);
    CHECK (notes[1].start == 5000);
    CHECK (notes[1].end == 9000);
}

TEST_CASE ("Single notes become chords", "[instruments][playhelper]")
{
    HelperFixture fixture;
    fixture.set ("chord", 4);
    fixture.set ("strum", 10);
    const std::vector<PlayedNote> notes = fixture.play ({{60, 0, 10000}}, 12000);
    CHECK (getKeys (notes) == std::vector<int>{60, 63, 67});
    CHECK (notes[1].start == 480);
    CHECK (notes[2].start == 960);
    for (const PlayedNote& note : notes)
    {
        CHECK (note.end == 10000);
    }
}

TEST_CASE ("Arpeggios follow the beat", "[instruments][playhelper]")
{
    const int blockSize = GENERATE (32, 512, 4096);
    HelperFixture fixture;
    fixture.set ("pattern", 1);
    fixture.set ("rate", 3);
    fixture.set ("gate", 0.5f);
    const std::vector<PlayedNote> chord{{67, 0, kBeat * 2}, {60, 0, kBeat * 2}, {64, 0, kBeat * 2}};

    const std::vector<PlayedNote> up = fixture.play (chord, kBeat * 3, blockSize);
    REQUIRE (up.size() == 8);
    CHECK (getKeys (up) == std::vector<int>{60, 64, 67, 60, 64, 67, 60, 64});
    for (size_t i = 0; i < up.size(); ++i)
    {
        CHECK (up[i].start == static_cast<int> (i) * kBeat / 4);
        CHECK (up[i].end == up[i].start + kBeat / 8);
    }
}

TEST_CASE ("Arpeggio patterns and octaves", "[instruments][playhelper]")
{
    HelperFixture fixture;
    const std::vector<PlayedNote> chord{{60, 0, kBeat * 2}, {64, 0, kBeat * 2}, {67, 0, kBeat * 2}};
    SECTION ("down")
    {
        fixture.set ("pattern", 2);
        CHECK (getKeys (fixture.play (chord, kBeat - 512)) == std::vector<int>{67, 64, 60, 67});
    }
    SECTION ("up and down")
    {
        fixture.set ("pattern", 3);
        CHECK (getKeys (fixture.play (chord, kBeat * 2)) == std::vector<int>{60, 64, 67, 64, 60, 64, 67, 64});
    }
    SECTION ("two octaves")
    {
        fixture.set ("pattern", 1);
        fixture.set ("octaves", 2);
        CHECK (getKeys (fixture.play (chord, kBeat * 2)) == std::vector<int>{60, 64, 67, 72, 76, 79, 60, 64});
    }
    SECTION ("all together repeats the notes")
    {
        fixture.set ("pattern", 6);
        fixture.set ("rate", 0);
        CHECK (getKeys (fixture.play (chord, kBeat * 2)) == std::vector<int>{60, 64, 67, 60, 64, 67});
    }
}

TEST_CASE ("Live arpeggios start with the key and stop with it", "[instruments][playhelper]")
{
    HelperFixture fixture;
    fixture.isPlaying = false;
    fixture.set ("pattern", 1);
    fixture.set ("gate", 0.5f);
    const std::vector<PlayedNote> notes = fixture.play ({{60, 5000, 5000 + kBeat}}, kBeat * 3);
    REQUIRE (notes.size() == 4);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        CHECK (std::abs (notes[i].start - 5000 - static_cast<int> (i) * kBeat / 4) <= 1);
        CHECK (notes[i].end > notes[i].start);
    }
}

TEST_CASE ("Swing delays every second sixteenth", "[instruments][playhelper]")
{
    HelperFixture fixture;
    fixture.set ("groove", 1);
    fixture.set ("groove_amount", 0.5f);
    std::vector<PlayedNote> steps;
    for (int i = 0; i < 4; ++i)
    {
        steps.push_back ({60 + i, i * kBeat / 4, i * kBeat / 4 + 2000});
    }
    const std::vector<PlayedNote> notes = fixture.play (steps, kBeat * 2);
    REQUIRE (notes.size() == 4);
    const std::vector<int> delays{0, 2000, 0, 2000};
    for (size_t i = 0; i < notes.size(); ++i)
    {
        CHECK (notes[i].start == steps[i].start + delays[i]);
        CHECK (notes[i].end - notes[i].start == 2000);
    }
}

TEST_CASE ("No note hangs after a sudden stop", "[instruments][playhelper]")
{
    HelperFixture fixture;
    fixture.set ("chord", 7);
    fixture.set ("pattern", 5);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    midi.ensureSize (kReservedBytes);
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
    fixture.helper.processBlock (audio, midi);
    midi.clear();
    midi.addEvent (juce::MidiMessage::allNotesOff (1), 10);
    fixture.helper.processBlock (audio, midi);
    int numOffs = 0;
    for (const juce::MidiMessageMetadata metadata : midi)
    {
        numOffs += metadata.getMessage().isNoteOff() ? 1 : 0;
    }
    CHECK (numOffs == 1);
    for (int block = 0; block < 100; ++block)
    {
        midi.clear();
        fixture.helper.processBlock (audio, midi);
        CHECK (midi.isEmpty());
    }
}

TEST_CASE ("The play helper belongs to the channel and can be undone", "[instruments][playhelper][ui]")
{
    SyntraLookAndFeel lookAndFeel;
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    {
        registerCoreBuiltins();
        registerInstrumentBuiltins();
        const std::unique_ptr<Project> project = createDemoProject();
        Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, kRate, 512});
        UiContext context{*project, engine};
        const Channel channel = project->getChannels().front();
        context.selectChannel (channel.getId());
        InstrumentPanel panel (context);
        panel.setSize (700, 420);
        CHECK (panel.getPlayHelper().findControl ("chord") == nullptr);

        panel.getPlayHelper().toggle();
        REQUIRE (channel.getMidiEffects().size() == 1);
        panel.getPlayHelper().refresh();
        CHECK (panel.getPlayHelper().findControl ("chord") != nullptr);
        BuiltinProcessor* helper = dynamic_cast<BuiltinProcessor*> (engine.getMidiEffectProcessor (channel.getId(), 0));
        REQUIRE (helper != nullptr);

        helper->getParameterState().getParameter ("octaves")->setValueNotifyingHost (1.0f);
        io::storeProcessorStates (*project, engine);
        const std::unique_ptr<juce::XmlElement> xml = project->getStateCopy().createXml();
        juce::String error;
        const std::unique_ptr<Project> loaded = Project::fromXmlString (xml->toString(), error);
        REQUIRE (loaded != nullptr);
        Engine other (loaded->getState(), loaded->getUndoManager(), EngineOptions{false, kRate, 512});
        BuiltinProcessor* restored = dynamic_cast<BuiltinProcessor*> (other.getMidiEffectProcessor (channel.getId(), 0));
        REQUIRE (restored != nullptr);
        CHECK (restored->getParameterState().getParameter ("octaves")->getValue() == 1.0f);

        CHECK (project->getUndoManager().undo());
        CHECK (channel.getMidiEffects().empty());
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}
