#include "ui/Metronome.h"

#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

namespace
{
std::vector<int> findClicks (const juce::AudioBuffer<float>& audio)
{
    std::vector<int> clicks;
    const float* data = audio.getReadPointer (0);
    int quiet = 10000;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        if (std::abs (data[i]) < 0.01f)
        {
            ++quiet;
            continue;
        }
        if (quiet > 2000)
        {
            clicks.push_back (i);
        }
        quiet = 0;
    }

    return clicks;
}

struct MetronomeFixture
{
    MetronomeFixture() { metronome.prepare (48000.0); }

    juce::AudioBuffer<float> render (int total, int blockSize, bool playing, double loopTicks = 1.0e9)
    {
        juce::AudioBuffer<float> audio (2, total);
        audio.clear();
        TransportState transport;
        transport.bpm = 120.0;
        transport.playing = playing;
        for (int start = 0; start < total; start += blockSize)
        {
            const int length = juce::jmin (blockSize, total - start);
            transport.tick = playing ? static_cast<int64_t> (std::fmod ((start + length) * 0.04, loopTicks)) : 0;
            juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, start, length);
            metronome.render (block.getArrayOfWritePointers(), 2, length, transport);
        }

        return audio;
    }

    std::unique_ptr<Project> project = Project::createDefault();
    std::unique_ptr<EngineFacade> engine = createFakeEngine (project->getState());
    Metronome metronome{*engine};
};
} // namespace

TEST_CASE ("The metronome ticks on every beat, stopped or playing", "[ui][metronome]")
{
    for (const bool playing : {false, true})
    {
        for (const int blockSize : {64, 441, 1024})
        {
            MetronomeFixture fixture;
            const std::vector<int> clicks = findClicks (fixture.render (240000, blockSize, playing));
            INFO ("playing " << playing << " block " << blockSize);
            REQUIRE (clicks.size() == 10);
            for (size_t i = 0; i < clicks.size(); ++i)
            {
                CHECK (std::abs (clicks[i] - static_cast<int> (i) * 24000) < 60);
            }
        }
    }
}

TEST_CASE ("The metronome follows the song when it loops", "[ui][metronome]")
{
    MetronomeFixture fixture;
    const std::vector<int> clicks = findClicks (fixture.render (240000, 480, true, 1440.0));
    REQUIRE (clicks.size() >= 10);
    CHECK (std::abs (clicks[0]) < 60);
    CHECK (std::abs (clicks[1] - 24000) < 60);
    CHECK (std::abs (clicks[2] - 36000) < 60);
    CHECK (std::abs (clicks[3] - 60000) < 60);
}

TEST_CASE ("The count-in ticks once per beat and then waits for the song", "[ui][metronome]")
{
    MetronomeFixture fixture;
    fixture.metronome.startCountIn (4);
    const std::vector<int> clicks = findClicks (fixture.render (96000, 480, false));
    CHECK (clicks.size() == 4);
    CHECK (fixture.metronome.isCountInDone());
    CHECK (findClicks (fixture.render (48000, 480, false)).empty());
    CHECK (findClicks (fixture.render (48000, 480, true)).size() == 2);
}
