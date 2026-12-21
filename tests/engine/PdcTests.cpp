#include "engine/Engine.h"
#include "engine/Renderer.h"
#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
/** Outputs a single sample of 1.0 at every note-on. */
class ClickInstrument final : public BuiltinProcessor
{
public:
    ClickInstrument() : BuiltinProcessor ("test-click", ProcessorKind::Instrument, defaultBuses (ProcessorKind::Instrument), {}) {}
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
                for (int c = 0; c < buffer.getNumChannels(); ++c)
                    buffer.setSample (c, m.samplePosition, 1.0f);
    }
    using BuiltinProcessor::processBlock;
};

/** Delays its input by kDelay samples and reports that as its latency, like a look-ahead plugin. */
class LatencyEffect final : public BuiltinProcessor
{
public:
    static constexpr int kDelay = 100;
    LatencyEffect() : BuiltinProcessor ("test-latency", ProcessorKind::Effect, defaultBuses (ProcessorKind::Effect), {})
    {
        setLatencySamples (kDelay);
        delay.prepare (kDelay);
    }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        delay.process (buffer, buffer.getNumChannels(), buffer.getNumSamples());
    }
    using BuiltinProcessor::processBlock;

private:
    PdcDelay delay;
};

void registerTestProcessors()
{
    registerCoreBuiltins();
    registerBuiltin ({"test-click", "Click", "Test", ProcessorKind::Instrument, [] { return std::make_unique<ClickInstrument>(); }});
    registerBuiltin ({"test-latency", "Latency", "Test", ProcessorKind::Effect, [] { return std::make_unique<LatencyEffect>(); }});
}

std::vector<int> clickPositions (const juce::AudioBuffer<float>& out)
{
    std::vector<int> positions;
    for (int i = 0; i < out.getNumSamples(); ++i)
        if (std::abs (out.getSample (0, i)) > 1.0e-4f)
            positions.push_back (i);
    return positions;
}
} // namespace

TEST_CASE ("PdcDelay delays by a fixed number of samples across blocks", "[engine][pdc]")
{
    PdcDelay d;
    d.prepare (5);
    juce::AudioBuffer<float> buf (2, 3);
    std::vector<float> outL;
    for (int block = 0; block < 4; ++block)
    {
        for (int i = 0; i < 3; ++i)
        {
            buf.setSample (0, i, (float) (block * 3 + i + 1));
            buf.setSample (1, i, -(float) (block * 3 + i + 1));
        }
        d.process (buf, 2, 3);
        for (int i = 0; i < 3; ++i)
        {
            outL.push_back (buf.getSample (0, i));
            CHECK (buf.getSample (1, i) == -buf.getSample (0, i));
        }
    }
    const std::vector<float> expected{0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7};
    CHECK (outL == expected);
}

TEST_CASE ("Delay compensation lines up every path to the master", "[engine][pdc]")
{
    RenderSnapshot snap;
    snap.maxBlockSize = 512;
    snap.inserts.resize (4); // master, 1, 2, 3
    for (int i = 0; i < 4; ++i)
        snap.inserts[(size_t) i].index = i;
    // insert 1 has 100 samples of effect latency, insert 2 has 30 and sends to insert 3, everything ends on the master;
    // insert 3 sidechains from insert 1
    snap.inserts[1].slots.resize (1);
    snap.inserts[1].slots[0].latency = 100;
    snap.inserts[2].slots.resize (1);
    snap.inserts[2].slots[0].latency = 30;
    snap.inserts[1].sends = {{0, 1.0f}};
    snap.inserts[2].sends = {{3, 1.0f}};
    snap.inserts[3].sends = {{0, 1.0f}};
    snap.inserts[3].sidechainSources = {{1, 1.0f}};
    snap.insertOrder = {1, 2, 3, 0};
    snap.channels.resize (3);
    snap.channels[0].insertPos = 1;
    snap.channels[1].insertPos = 2;
    snap.channels[2].insertPos = 2;
    snap.channels[2].latency = 10; // e.g. a hosted instrument

    computeDelayCompensation (snap);

    CHECK (snap.inserts[2].inputLatency == 10);
    CHECK (snap.channels[0].pdc.delay == 0);
    CHECK (snap.channels[1].pdc.delay == 10); // waits for the slower channel on the same insert
    CHECK (snap.channels[2].pdc.delay == 0);
    // insert 3 gets 40 from insert 2 and 100 from the sidechain: it waits for the sidechain
    CHECK (snap.inserts[3].inputLatency == 100);
    CHECK (snap.inserts[2].sendPdc[0].delay == 60);
    CHECK (snap.inserts[3].sidechainPdc[0].delay == 0);
    // master: 100 from insert 1, 100 from insert 3
    CHECK (snap.inserts[0].inputLatency == 100);
    CHECK (snap.inserts[1].sendPdc[0].delay == 0);
    CHECK (snap.inserts[3].sendPdc[0].delay == 0);
    CHECK (snap.inserts[0].clipPdc.delay == 100); // audio clips on the master wait too
    CHECK (snap.outputLatency == 100);
}

TEST_CASE ("Engine compensates plugin latency between parallel inserts", "[engine][pdc]")
{
    registerTestProcessors();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr);
    auto a = project->addChannel ("A", "builtin:test-click", nullptr);
    auto b = project->addChannel ("B", "builtin:test-click", nullptr);
    a.setMixerInsert (1, nullptr);
    b.setMixerInsert (2, nullptr);
    project->getInsert (1).setSlotProcessor (0, "builtin:test-latency", nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.getNoteList (a.getId(), true, nullptr).addNote (960, 120, 60, 1.0f, nullptr);
    pattern.getNoteList (b.getId(), true, nullptr).addNote (960, 120, 60, 1.0f, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512});
    engine.play();
    juce::AudioBuffer<float> out (2, 48000);
    out.clear();
    engine.renderOffline (out);

    // both clicks arrive together (one position), LatencyEffect::kDelay samples after the note (checked below)
    const auto clicks = clickPositions (out);
    REQUIRE (clicks.size() == 1);

    // without the effect nothing is delayed
    project->getInsert (1).getSlot (0).setBypassed (true, nullptr);
    engine.rebuildNow();
    engine.setPositionTicks (0);
    out.clear();
    engine.renderOffline (out);
    const auto direct = clickPositions (out);
    REQUIRE (direct.size() == 1);
    CHECK (std::abs (direct[0] - 24000) <= 2); // the note's position (sequencer rounding)
    CHECK (clicks[0] - direct[0] == LatencyEffect::kDelay);
}

TEST_CASE ("The transport reports the audible position, behind the sequencer by the plugin latency", "[engine][pdc]")
{
    registerTestProcessors();
    auto project = Project::createDefault();
    project->setBpm (120.0, nullptr); // 0.04 ticks per sample at 48 kHz
    auto a = project->addChannel ("A", "builtin:test-click", nullptr);
    a.setMixerInsert (1, nullptr);
    project->getCurrentPattern().getNoteList (a.getId(), true, nullptr).addNote (0, 120, 60, 1.0f, nullptr);
    project->getCurrentPattern().setLengthTicks (4 * 960, nullptr);

    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 480});
    engine.play();
    juce::AudioBuffer<float> out (2, 4800);
    engine.renderOffline (out);
    CHECK (engine.getTransportState().tick == 192); // no latency: the sequencer position

    project->getInsert (1).setSlotProcessor (0, "builtin:test-latency", nullptr);
    engine.rebuildNow();
    engine.setPositionTicks (0);
    engine.renderOffline (out);
    CHECK (engine.getTransportState().tick == 188); // (4800 - 100) samples * 0.04

    // the first 100 samples after a jump play nothing new: the jump target is shown
    engine.setPositionTicks (960);
    juce::AudioBuffer<float> shortBlock (2, 64);
    engine.renderOffline (shortBlock);
    CHECK (engine.getTransportState().tick == 960);

    engine.stop();
    engine.renderOffline (shortBlock);
    CHECK (engine.getTransportState().tick == 0);
}
