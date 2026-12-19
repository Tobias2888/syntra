#include "engine/Renderer.h"
#include "engine/TestToneInstrument.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
std::unique_ptr<RenderSnapshot> makeSnapshot (std::shared_ptr<juce::AudioProcessor> proc, juce::int64 hash, bool muted = false)
{
    auto s = std::make_unique<RenderSnapshot>();
    s->sampleRate = 48000.0;
    s->maxBlockSize = 512;
    RenderSnapshot::ChannelRender ch;
    ch.idHash = hash;
    ch.processor = std::move (proc);
    ch.muted = muted;
    ch.scratch.setSize (2, 512);
    ch.midi.ensureSize (1024);
    s->channels.push_back (std::move (ch));
    RenderSnapshot::InsertRender master;
    master.buffer.setSize (2, 512);
    s->inserts.push_back (std::move (master));
    s->insertOrder = {0};
    return s;
}

float renderPeak (Renderer& r, int blocks, int blockSize)
{
    juce::AudioBuffer<float> out (2, blockSize);
    float peak = 0.0f;
    for (int i = 0; i < blocks; ++i)
    {
        r.process (out.getArrayOfWritePointers(), 2, blockSize);
        peak = std::max (peak, out.getMagnitude (0, blockSize));
    }
    return peak;
}
} // namespace

TEST_CASE ("Renderer plays a previewed note through a published snapshot", "[renderer]")
{
    Renderer r;
    r.setDeviceConfig (48000.0, 512);
    auto tone = std::make_shared<TestToneInstrument>();
    tone->prepareToPlay (48000.0, 512);
    const auto hash = juce::String ("chan-1").hashCode64();

    CHECK (renderPeak (r, 2, 256) == 0.0f); // no snapshot yet
    CHECK_FALSE (r.isOutputActive());

    r.publish (makeSnapshot (tone, hash));
    CHECK (renderPeak (r, 1, 256) == 0.0f); // snapshot active, no note
    CHECK (r.isOutputActive());

    r.pushCommand ({EngineCommand::Type::NoteOn, hash, 69, 1.0f});
    CHECK (renderPeak (r, 4, 1000) > 0.05f); // block bigger than maxBlockSize is chunked

    auto meter = r.readMeter (0);
    CHECK (meter.peakL > 0.05f);
    CHECK (r.readMeter (0).peakL == 0.0f); // peak resets after reading
}

TEST_CASE ("Muted channels and unknown channel ids are silent", "[renderer]")
{
    Renderer r;
    r.setDeviceConfig (48000.0, 512);
    auto tone = std::make_shared<TestToneInstrument>();
    tone->prepareToPlay (48000.0, 512);
    const auto hash = juce::String ("a").hashCode64();

    r.publish (makeSnapshot (tone, hash, true));
    renderPeak (r, 1, 64);
    r.pushCommand ({EngineCommand::Type::NoteOn, hash, 60, 1.0f});
    CHECK (renderPeak (r, 4, 512) == 0.0f);

    r.publish (makeSnapshot (tone, hash, false));
    r.pushCommand ({EngineCommand::Type::AllNotesOff});
    renderPeak (r, 200, 512); // let release finish
    r.pushCommand ({EngineCommand::Type::NoteOn, juce::String ("b").hashCode64(), 60, 1.0f});
    CHECK (renderPeak (r, 4, 512) == 0.0f);
}

TEST_CASE ("Snapshot with a different sample rate than the device is not used", "[renderer]")
{
    Renderer r;
    r.setDeviceConfig (44100.0, 512);
    auto tone = std::make_shared<TestToneInstrument>();
    tone->prepareToPlay (48000.0, 512);
    const auto hash = juce::String ("a").hashCode64();
    r.publish (makeSnapshot (tone, hash));
    r.pushCommand ({EngineCommand::Type::NoteOn, hash, 60, 1.0f});
    CHECK (renderPeak (r, 4, 512) == 0.0f);
    CHECK_FALSE (r.isOutputActive());
}

TEST_CASE ("Old snapshots are released only through collectGarbage", "[renderer]")
{
    Renderer r;
    r.setDeviceConfig (48000.0, 512);
    auto tone = std::make_shared<TestToneInstrument>();
    tone->prepareToPlay (48000.0, 512);

    r.publish (makeSnapshot (tone, 1));
    renderPeak (r, 1, 64);
    r.publish (makeSnapshot (tone, 2));
    renderPeak (r, 1, 64); // swaps; first snapshot now retired, still holds a reference
    CHECK (tone.use_count() == 3);
    r.collectGarbage();
    CHECK (tone.use_count() == 2);
}

TEST_CASE ("Transport advances while playing and wraps at the loop end", "[renderer]")
{
    Renderer r;
    r.setDeviceConfig (48000.0, 512);
    auto snap = makeSnapshot (std::make_shared<TestToneInstrument>(), 1);
    snap->channels[0].processor->prepareToPlay (48000.0, 512);
    snap->bpm = 120.0; // 2 beats per second = 1920 ticks per second
    r.publish (std::move (snap));

    renderPeak (r, 1, 480);
    CHECK (r.getTransportState().tick == 0);

    r.pushCommand ({EngineCommand::Type::Play});
    renderPeak (r, 100, 480); // 48000 samples = 1 s
    CHECK (r.getTransportState().playing);
    CHECK (std::abs (r.getTransportState().tick - 1920) <= 1);

    EngineCommand loop{EngineCommand::Type::SetLoop};
    loop.a = 0;
    loop.b = 960;
    r.pushCommand (loop);
    EngineCommand pos{EngineCommand::Type::SetPosition};
    pos.a = 0;
    r.pushCommand (pos);
    renderPeak (r, 100, 480); // 1920 ticks in a 960 tick loop
    CHECK (r.getTransportState().tick < 960);

    r.pushCommand ({EngineCommand::Type::Stop});
    renderPeak (r, 1, 480);
    CHECK_FALSE (r.getTransportState().playing);
}

TEST_CASE ("Playing from the middle of a note sounds the rest of it", "[renderer]")
{
    constexpr juce::int64 kBar = kPpq * 4;
    const juce::int64 hash = juce::String ("pad").hashCode64();
    const auto makeSong = [hash] (juce::int64 length)
    {
        std::shared_ptr<TestToneInstrument> tone = std::make_shared<TestToneInstrument>();
        tone->prepareToPlay (48000.0, 512);
        std::unique_ptr<RenderSnapshot> snapshot = makeSnapshot (tone, hash);
        snapshot->patternSequence.length = kBar * 2;
        snapshot->patternSequence.events = {{0, 0, 0x90, 60, 100, length}, {length, 0, 0x80, 60, 0}};
        return snapshot;
    };

    Renderer r;
    r.setDeviceConfig (48000.0, 512);
    r.publish (makeSong (kBar));
    r.pushCommand ({EngineCommand::Type::SetPosition, 0, 0, 0.0f, kBar / 2});
    CHECK (renderPeak (r, 2, 512) == 0.0f);
    r.pushCommand ({EngineCommand::Type::Play});
    CHECK (renderPeak (r, 4, 512) > 0.05f);

    r.pushCommand ({EngineCommand::Type::SetPosition, 0, 0, 0.0f, kBar + kPpq});
    renderPeak (r, 60, 512);
    CHECK (renderPeak (r, 4, 512) < 0.001f);
    r.pushCommand ({EngineCommand::Type::SetPosition, 0, 0, 0.0f, kBar / 4});
    CHECK (renderPeak (r, 4, 512) > 0.05f);

    Renderer hits;
    hits.setDeviceConfig (48000.0, 512);
    hits.publish (makeSong (kPpq / 4));
    hits.pushCommand ({EngineCommand::Type::SetPosition, 0, 0, 0.0f, kPpq / 8});
    hits.pushCommand ({EngineCommand::Type::Play});
    CHECK (renderPeak (hits, 8, 512) == 0.0f);
}

TEST_CASE ("A loop that begins inside a note sounds it every time around", "[renderer]")
{
    constexpr juce::int64 kBar = kPpq * 4;
    const juce::int64 hash = juce::String ("pad").hashCode64();
    std::shared_ptr<TestToneInstrument> tone = std::make_shared<TestToneInstrument>();
    tone->prepareToPlay (48000.0, 512);
    std::unique_ptr<RenderSnapshot> snapshot = makeSnapshot (tone, hash);
    snapshot->patternSequence.length = kBar;
    snapshot->patternSequence.events = {{0, 0, 0x90, 60, 100, kBar}, {kBar, 0, 0x80, 60, 0}};

    Renderer r;
    r.setDeviceConfig (48000.0, 512);
    r.publish (std::move (snapshot));
    EngineCommand loop{EngineCommand::Type::SetLoop};
    loop.a = kPpq;
    loop.b = kPpq * 2;
    r.pushCommand (loop);
    r.pushCommand ({EngineCommand::Type::Play});
    for (int round = 0; round < 12; ++round)
    {
        CHECK (renderPeak (r, 10, 512) > 0.05f);
    }
}
