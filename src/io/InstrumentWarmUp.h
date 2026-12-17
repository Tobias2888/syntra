#pragma once

#include "engine/Engine.h"
#include "model/Model.h"

#include <map>

namespace syntra::io
{
class InstrumentWarmUp final
{
public:
    InstrumentWarmUp (const Project& project, Engine& engine, double sampleRate, const juce::String& patternId);

    bool isFinished() const noexcept { return instruments.empty(); }
    bool isWaiting() const;
    void advance();

private:
    struct Instrument
    {
        juce::AudioProcessor* processor = nullptr;
        std::map<int, float> silentKeys;
        std::map<int, float>::iterator next;
        juce::uint32 lastProgress = 0;
        juce::uint32 nextRound = 0;
        bool neverSilent = false;
    };

    void findInstruments (const Project& project, Engine& engine, const juce::String& patternId);
    bool isKeyAudible (Instrument& instrument, int key, float velocity);
    float process (juce::AudioProcessor& processor, juce::MidiBuffer& midi);
    void silence (Instrument& instrument);

    static constexpr int kBlockSize = 512;

    const double sampleRate;
    const juce::uint32 started = juce::Time::getMillisecondCounter();
    std::vector<Instrument> instruments;
    juce::AudioBuffer<float> audio;
};
} // namespace syntra::io
