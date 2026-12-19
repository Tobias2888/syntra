#include "io/InstrumentWarmUp.h"

#include "engine/BuiltinProcessor.h"

namespace syntra::io
{
namespace
{
    constexpr juce::uint32 kRoundMs = 100;
    constexpr juce::uint32 kPatienceMs = 5000;
    constexpr juce::uint32 kLimitMs = 60000;
    constexpr double kProbeSeconds = 0.25;
    constexpr double kSilenceSeconds = 10.0;
    constexpr float kAudible = 1.0e-4f;
    constexpr float kSilent = 1.0e-5f;
    constexpr int kNumMidiChannels = 16;
    constexpr int kAllSoundOff = 120;
    constexpr int kAllNotesOff = 123;
} // namespace

InstrumentWarmUp::InstrumentWarmUp (const Project& project, Engine& engine, double rate, const juce::String& patternId) : sampleRate (rate)
{
    findInstruments (project, engine, patternId);
}

void InstrumentWarmUp::findInstruments (const Project& project, Engine& engine, const juce::String& patternId)
{
    const juce::StringArray soloed = project.getSoloedChannelIds();
    for (const Channel& channel : project.getChannels())
    {
        const bool isSilent = channel.isMuted() && !soloed.contains (channel.getId());
        juce::AudioProcessor* processor = isSilent ? nullptr : engine.getChannelProcessor (channel.getId());
        if (processor == nullptr || dynamic_cast<BuiltinProcessor*> (processor) != nullptr)
            continue;

        std::map<int, float> keys;
        for (Pattern pattern : project.getPatterns())
        {
            if (patternId.isNotEmpty() && pattern.getId() != patternId)
                continue;

            const NoteList notes = pattern.getNoteList (channel.getId(), false, nullptr);
            if (!notes.isValid())
                continue;

            for (const Note& note : notes.getNotes())
            {
                const int key = juce::jlimit (0, 127, note.getKey() + juce::roundToInt (channel.getPitch()));
                keys[key] = juce::jmax (keys[key], note.getVelocity());
            }
        }
        if (keys.empty())
            continue;

        instruments.push_back ({processor, std::move (keys), {}, started, started, false});
    }
    for (Instrument& instrument : instruments)
    {
        instrument.next = instrument.silentKeys.begin();
    }
}

bool InstrumentWarmUp::isWaiting() const
{
    return !instruments.empty() && juce::Time::getMillisecondCounter() < instruments.back().nextRound;
}

void InstrumentWarmUp::advance()
{
    if (isFinished() || isWaiting())
        return;

    Instrument& instrument = instruments.back();
    const juce::uint32 now = juce::Time::getMillisecondCounter();
    if (instrument.next == instrument.silentKeys.end())
    {
        const bool gaveUp = now - instrument.lastProgress > kPatienceMs || now - started > kLimitMs;
        if (instrument.silentKeys.empty() || instrument.neverSilent || gaveUp)
        {
            instruments.pop_back();
            return;
        }

        instrument.next = instrument.silentKeys.begin();
        instrument.nextRound = now + kRoundMs;
        return;
    }

    const bool audible = isKeyAudible (instrument, instrument.next->first, instrument.next->second);
    silence (instrument);
    if (instrument.neverSilent)
    {
        instrument.next = instrument.silentKeys.end();
        return;
    }
    if (!audible)
    {
        ++instrument.next;
        return;
    }

    instrument.next = instrument.silentKeys.erase (instrument.next);
    instrument.lastProgress = juce::Time::getMillisecondCounter();
}

float InstrumentWarmUp::process (juce::AudioProcessor& processor, juce::MidiBuffer& midi)
{
    const int numChannels = juce::jmax (2, processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels());
    audio.setSize (numChannels, kBlockSize, false, false, true);
    audio.clear();
    processor.processBlock (audio, midi);
    midi.clear();
    return audio.getMagnitude (0, kBlockSize);
}

bool InstrumentWarmUp::isKeyAudible (Instrument& instrument, int key, float velocity)
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, key, velocity), 0);
    const int numBlocks = static_cast<int> (std::ceil (kProbeSeconds * sampleRate / kBlockSize));
    bool audible = false;
    for (int block = 0; block < numBlocks && !audible; ++block)
    {
        audible = process (*instrument.processor, midi) > kAudible;
    }

    midi.addEvent (juce::MidiMessage::noteOff (1, key), 0);
    process (*instrument.processor, midi);
    return audible;
}

void InstrumentWarmUp::silence (Instrument& instrument)
{
    juce::MidiBuffer midi;
    for (int channel = 1; channel <= kNumMidiChannels; ++channel)
    {
        midi.addEvent (juce::MidiMessage::controllerEvent (channel, kAllNotesOff, 0), 0);
        midi.addEvent (juce::MidiMessage::controllerEvent (channel, kAllSoundOff, 0), 0);
    }

    const int numBlocks = static_cast<int> (std::ceil (kSilenceSeconds * sampleRate / kBlockSize));
    for (int block = 0; block < numBlocks; ++block)
    {
        if (process (*instrument.processor, midi) < kSilent)
            return;
    }

    instrument.neverSilent = true;
}
} // namespace syntra::io
