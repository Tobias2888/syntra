#include "engine/Engine.h"
#include "model/Model.h"

#include <catch2/catch_test_macros.hpp>

using namespace syntra;

TEST_CASE ("100 channels with effects render and report their CPU load", "[engine][stress]")
{
    registerCoreBuiltins();
    auto project = Project::createDefault();
    project->setBpm (140.0, nullptr);
    auto pattern = project->getCurrentPattern();
    pattern.setLengthTicks (4 * 960, nullptr);
    for (int i = 0; i < 100; ++i)
    {
        auto ch = project->addChannel ("Ch " + juce::String (i), "builtin:testtone", nullptr);
        ch.setMixerInsert (1 + i % 16, nullptr);
        ch.setVolume (0.3f, nullptr);
        auto list = pattern.getNoteList (ch.getId(), true, nullptr);
        for (int step = 0; step < 16; ++step)
            if ((step + i) % 3 == 0)
                list.addNote (step * 240, 200, 36 + (i * 7 + step) % 60, 0.7f, nullptr);
    }
    for (int insert = 1; insert <= 16; ++insert)
    {
        project->getInsert (insert).setSlotProcessor (0, "builtin:eq", nullptr);
        project->getInsert (insert).setSlotProcessor (1, insert % 2 == 0 ? "builtin:compressor" : "builtin:delay", nullptr);
        project->getInsert (insert).setVolume (0.4f, nullptr);
    }
    project->getInsert (0).setSlotProcessor (0, "builtin:limiter", nullptr);

    Engine engine (project->getState(), project->getUndoManager(), EngineOptions{false, 48000.0, 512});
    engine.getProcessorLoads(); // start of the measurement
    engine.play();

    const int seconds = 4;
    juce::AudioBuffer<float> out (2, 48000 * seconds);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    engine.renderOffline (out);
    const double elapsed = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
    UNSCOPED_INFO ("rendered " << seconds << " s of 100 channels + 33 effects in " << elapsed << " s");

    // sane output
    bool finite = true;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < out.getNumSamples(); ++i)
            finite = finite && std::isfinite (out.getSample (c, i));
    CHECK (finite);
    CHECK (out.getMagnitude (0, out.getNumSamples()) > 0.05f);
    CHECK (out.getMagnitude (0, out.getNumSamples()) <= 1.0f); // master limiter

    const auto loads = engine.getProcessorLoads();
    CHECK (loads.size() == 100 + 33);
    double total = 0.0;
    for (auto& l : loads)
    {
        CHECK (l.load >= 0.0f);
        total += l.load;
    }
    CHECK (total > 0.0);
    CHECK (total < elapsed / seconds * 1.05 + 0.01); // the parts cannot take longer than the whole render
    CHECK (std::any_of (loads.begin(), loads.end(), [] (const ProcessorLoad& l) { return l.target == "insert:0/slot:0"; }));
}
