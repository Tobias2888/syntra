#include "instruments/PlayHelper.h"

#include "instruments/InstrumentParameters.h"

#include <algorithm>

namespace syntra
{
namespace
{
    constexpr int kAllSoundOff = 120;
    constexpr int kAllNotesOff = 123;
    constexpr double kLateShare = 0.25;
    constexpr juce::uint32 kRandomSeed = 0x2545f491;
    constexpr float kSoftVelocity = 0.75f;

    enum Pattern
    {
        patternOff,
        patternUp,
        patternDown,
        patternUpDown,
        patternPlayed,
        patternRandom,
        patternRepeat
    };

    enum Groove
    {
        grooveOff,
        grooveSwing16,
        grooveSwing8,
        grooveLaidBack,
        grooveHuman
    };

    constexpr InstrumentParameter kParameters[] = {
        {"chord", "Chord", 0, 0, 0, 0, 0, "", "Off|Octave|Fifth|Major|Minor|Sus 2|Sus 4|Major 7|Minor 7|Seventh|Diminished"},
        {"strum", "Strum", 0, 100, 1, 0, 0, "ms", nullptr},
        {"pattern", "Pattern", 0, 0, 0, 0, 0, "", "Off|Up|Down|Up and down|As played|Random|All together"},
        {"rate", "Speed", 0, 0, 0, 0, 3, "", "1/4|1/8|1/8 T|1/16|1/16 T|1/32"},
        {"octaves", "Octaves", 1, 4, 1, 0, 1, "", nullptr},
        {"gate", "Length", 0.05f, 1, 0.01f, 0, 0.8f, "", nullptr},
        {"groove", "Groove", 0, 0, 0, 0, 0, "", "Off|Swing 1/16|Swing 1/8|Laid back|Human"},
        {"groove_amount", "Amount", 0, 1, 0.01f, 0, 0.5f, "", nullptr}};

    struct ChordShape
    {
        std::array<int, 4> offsets;
        int size;
    };

    constexpr std::array<ChordShape, 11> kChords{{{{0}, 1},
                                                  {{0, 12}, 2},
                                                  {{0, 7}, 2},
                                                  {{0, 4, 7}, 3},
                                                  {{0, 3, 7}, 3},
                                                  {{0, 2, 7}, 3},
                                                  {{0, 5, 7}, 3},
                                                  {{0, 4, 7, 11}, 4},
                                                  {{0, 3, 7, 10}, 4},
                                                  {{0, 4, 7, 10}, 4},
                                                  {{0, 3, 6}, 3}}};
    constexpr std::array<double, 6> kStepBeats{1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};

    int toIndex (const ParamRef& parameter) noexcept { return juce::roundToInt (parameter.load()); }
} // namespace

PlayHelper::PlayHelper()
    : BuiltinProcessor (kTypeId, ProcessorKind::MidiFx, defaultBuses (ProcessorKind::MidiFx),
                        createInstrumentLayout (kParameters, std::size (kParameters)))
    , chord (paramRef ("chord"))
    , strum (paramRef ("strum"))
    , pattern (paramRef ("pattern"))
    , rate (paramRef ("rate"))
    , octaves (paramRef ("octaves"))
    , gate (paramRef ("gate"))
    , groove (paramRef ("groove"))
    , grooveAmount (paramRef ("groove_amount"))
{
    output.ensureSize (kMaxEvents * 16);
}

void PlayHelper::prepareToPlay (double newRate, int)
{
    sampleRate = newRate;
    clearNotes();
}

void PlayHelper::clearNotes() noexcept
{
    numEvents = 0;
    numHeld = 0;
    lastStep = -1;
    startsNow = false;
    stepCount = 0;
    random = kRandomSeed;
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        sounding[static_cast<size_t> (channel)].fill (0);
        chordOf[static_cast<size_t> (channel)].fill (0);
        grooveDelays[static_cast<size_t> (channel)].fill (0);
    }
}

void PlayHelper::silence (int sample) noexcept
{
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        for (int key = 0; key < kNumKeys; ++key)
        {
            if (sounding[static_cast<size_t> (channel)][static_cast<size_t> (key)] > 0)
            {
                const juce::uint8 off[]{static_cast<juce::uint8> (0x80 | channel), static_cast<juce::uint8> (key), 0};
                output.addEvent (off, 3, sample);
            }
        }
    }
    clearNotes();
}

void PlayHelper::readTransport() noexcept
{
    const bool wasPlaying = transport.playing;
    double bpm = 120.0;
    double beat = freeBeat;
    transport.playing = false;
    if (juce::AudioPlayHead* head = getPlayHead())
    {
        const juce::Optional<juce::AudioPlayHead::PositionInfo> position = head->getPosition();
        if (position.hasValue())
        {
            bpm = position->getBpm().orFallback (bpm);
            transport.playing = position->getIsPlaying();
            beat = transport.playing ? position->getPpqPosition().orFallback (beat) : beat;
        }
    }

    transport.beatsPerSample = bpm / 60.0 / sampleRate;
    if (transport.playing != wasPlaying || beat < transport.beat)
    {
        lastStep = -1;
    }
    transport.beat = beat;
}

void PlayHelper::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    const int numSamples = audio.getNumSamples();
    blockStartTime = clock;
    readTransport();
    output.clear();
    const int currentPattern = toIndex (pattern);
    if ((lastPattern == patternOff) != (currentPattern == patternOff))
    {
        numHeld = 0;
        for (int channel = 0; channel < kNumChannels; ++channel)
        {
            for (int key = 0; key < kNumKeys; ++key)
            {
                if (sounding[static_cast<size_t> (channel)][static_cast<size_t> (key)] > 0)
                {
                    sounding[static_cast<size_t> (channel)][static_cast<size_t> (key)] = 1;
                    schedule (channel, key, 0, false, clock);
                }
            }
        }
    }
    lastPattern = currentPattern;

    for (const juce::MidiMessageMetadata message : midi)
    {
        const juce::int64 time = clock + message.samplePosition;
        runSteps (time);
        const int status = message.data[0] & 0xf0;
        if (message.numBytes == 3 && (status == 0x90 || status == 0x80))
        {
            handleNote (message, time);
            continue;
        }
        if (message.numBytes == 3 && status == 0xb0 && (message.data[1] == kAllSoundOff || message.data[1] == kAllNotesOff))
        {
            silence (message.samplePosition);
        }
        output.addEvent (message.data, message.numBytes, message.samplePosition);
    }

    runSteps (clock + numSamples);
    sendDue (clock, clock + numSamples);
    clock += numSamples;
    freeBeat += transport.beatsPerSample * numSamples;
    midi.clear();
    midi.addEvents (output, 0, -1, 0);
}

void PlayHelper::handleNote (const juce::MidiMessageMetadata& message, juce::int64 time) noexcept
{
    const int channel = message.data[0] & 0x0f;
    const int key = message.data[1] & 0x7f;
    const int velocity = message.data[2] & 0x7f;
    const bool isOn = (message.data[0] & 0xf0) == 0x90 && velocity > 0;
    playChord (channel, key, velocity, isOn, time);
}

void PlayHelper::playChord (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept
{
    juce::uint8& remembered = chordOf[static_cast<size_t> (channel)][static_cast<size_t> (key)];
    if (isOn)
    {
        remembered = static_cast<juce::uint8> (juce::jlimit (0, static_cast<int> (kChords.size()) - 1, toIndex (chord)));
    }

    const ChordShape& shape = kChords[remembered];
    const juce::int64 spacing = isOn ? static_cast<juce::int64> (strum.load() * 0.001 * sampleRate) : 0;
    for (int i = 0; i < shape.size; ++i)
    {
        const int chordKey = key + shape.offsets[static_cast<size_t> (i)];
        if (chordKey < kNumKeys)
        {
            enterNote (channel, chordKey, velocity, isOn, time + spacing * i);
        }
    }
}

void PlayHelper::enterNote (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept
{
    if (toIndex (pattern) == patternOff)
    {
        playNote (channel, key, velocity, isOn, time);
        return;
    }
    if (isOn)
    {
        holdNote (channel, key, velocity, time);
        return;
    }

    releaseHeldNote (channel, key);
}

void PlayHelper::holdNote (int channel, int key, int velocity, juce::int64 time) noexcept
{
    if (numHeld == kMaxHeld)
        return;

    if (numHeld == 0)
    {
        stepCount = 0;
        if (!transport.playing)
        {
            freeBeat = -static_cast<double> (time - blockStartTime) * transport.beatsPerSample;
            transport.beat = freeBeat;
            lastStep = -1;
        }
        const double steps = getBeat (time) / getStepBeats();
        const double sinceStep = steps - std::floor (steps);
        startsNow = !transport.playing || sinceStep < kLateShare;
        startTime = time;
        lastStep = static_cast<juce::int64> (std::floor (steps));
    }
    held[static_cast<size_t> (numHeld++)] = {static_cast<juce::uint8> (channel), static_cast<juce::uint8> (key),
                                             static_cast<juce::uint8> (velocity)};
}

void PlayHelper::releaseHeldNote (int channel, int key) noexcept
{
    for (int i = 0; i < numHeld; ++i)
    {
        const HeldNote& note = held[static_cast<size_t> (i)];
        if (note.channel != channel || note.key != key)
            continue;

        std::move (held.begin() + i + 1, held.begin() + numHeld, held.begin() + i);
        --numHeld;
        return;
    }
}

double PlayHelper::getStepBeats() const noexcept
{
    return kStepBeats[static_cast<size_t> (juce::jlimit (0, static_cast<int> (kStepBeats.size()) - 1, toIndex (rate)))];
}

double PlayHelper::getBeat (juce::int64 time) const noexcept
{
    return transport.beat + static_cast<double> (time - blockStartTime) * transport.beatsPerSample;
}

juce::int64 PlayHelper::getStepTime (juce::int64 step) const noexcept
{
    const double beats = static_cast<double> (step) * getStepBeats() - transport.beat;
    return blockStartTime + static_cast<juce::int64> (std::ceil (beats / transport.beatsPerSample - 1.0e-6));
}

void PlayHelper::runSteps (juce::int64 until) noexcept
{
    if (startsNow && startTime < until)
    {
        startsNow = false;
        if (numHeld > 0)
        {
            playStep (startTime);
        }
    }
    if (numHeld == 0 || toIndex (pattern) == patternOff)
        return;

    if (lastStep < 0)
    {
        lastStep = static_cast<juce::int64> (std::ceil (transport.beat / getStepBeats() - 1.0e-6)) - 1;
    }
    for (juce::int64 time = getStepTime (lastStep + 1); time < until; time = getStepTime (lastStep + 1))
    {
        ++lastStep;
        playStep (juce::jmax (time, blockStartTime));
    }
}

PlayHelper::HeldNote PlayHelper::getSortedNote (int index) const noexcept
{
    for (int i = 0; i < numHeld; ++i)
    {
        const HeldNote& note = held[static_cast<size_t> (i)];
        int rank = 0;
        for (int other = 0; other < numHeld; ++other)
        {
            const juce::uint8 key = held[static_cast<size_t> (other)].key;
            rank += key < note.key || (key == note.key && other < i) ? 1 : 0;
        }
        if (rank == index)
            return note;
    }

    return held[0];
}

PlayHelper::HeldNote PlayHelper::pickNote (int step, int numNotes) noexcept
{
    const int choice = toIndex (pattern);
    int position = step % numNotes;
    if (choice == patternDown)
    {
        position = numNotes - 1 - position;
    }
    if (choice == patternUpDown && numNotes > 1)
    {
        position = step % (numNotes * 2 - 2);
        position = position < numNotes ? position : numNotes * 2 - 2 - position;
    }
    if (choice == patternRandom)
    {
        position = static_cast<int> (nextRandom (random) % static_cast<juce::uint32> (numNotes));
    }

    const int octave = position / numHeld;
    HeldNote note = choice == patternPlayed ? held[static_cast<size_t> (position % numHeld)] : getSortedNote (position % numHeld);
    note.key = static_cast<juce::uint8> (juce::jmin (kNumKeys - 1, note.key + 12 * octave));
    return note;
}

void PlayHelper::playStep (juce::int64 time) noexcept
{
    const juce::int64 length =
        juce::jmax ((juce::int64) 1, static_cast<juce::int64> (gate.load() * getStepBeats() / transport.beatsPerSample));
    const int step = stepCount++;
    if (toIndex (pattern) == patternRepeat)
    {
        for (int i = 0; i < numHeld; ++i)
        {
            const HeldNote& note = held[static_cast<size_t> (i)];
            playNote (note.channel, note.key, note.velocity, true, time);
            playNote (note.channel, note.key, 0, false, time + length);
        }
        return;
    }

    const HeldNote note = pickNote (step, numHeld * juce::jmax (1, toIndex (octaves)));
    playNote (note.channel, note.key, note.velocity, true, time);
    playNote (note.channel, note.key, 0, false, time + length);
}

juce::int64 PlayHelper::getGrooveDelay (juce::int64 time) const noexcept
{
    const int choice = toIndex (groove);
    if (choice == grooveOff || !transport.playing)
        return 0;

    const double beat = getBeat (time) + 1.0e-6;
    const juce::int64 sixteenth = static_cast<juce::int64> (std::floor (beat * 4.0 + 0.5));
    double delay = 0.0;
    if (choice == grooveSwing16)
    {
        delay = sixteenth % 2 == 1 ? 0.25 / 1.5 : 0.0;
    }
    if (choice == grooveSwing8)
    {
        delay = static_cast<juce::int64> (std::floor (beat * 2.0 + 0.5)) % 2 == 1 && sixteenth % 2 == 0 ? 0.5 / 1.5 : 0.0;
    }
    if (choice == grooveLaidBack)
    {
        delay = sixteenth % 8 == 4 ? 0.08 : 0.03;
    }
    if (choice == grooveHuman)
    {
        juce::uint32 seed = static_cast<juce::uint32> (sixteenth + 1) * 2654435761u | 1u;
        nextRandom (seed);
        delay = static_cast<double> (nextRandom (seed) >> 16) / 65536.0 * 0.06;
    }
    return static_cast<juce::int64> (delay * grooveAmount.load() / transport.beatsPerSample);
}

void PlayHelper::playNote (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept
{
    juce::int32& delay = grooveDelays[static_cast<size_t> (channel)][static_cast<size_t> (key)];
    if (isOn)
    {
        delay = static_cast<juce::int32> (getGrooveDelay (time));
        const bool isSoft = toIndex (groove) == grooveHuman && transport.playing && delay % 3 == 1;
        velocity = isSoft ? juce::jmax (1, juce::roundToInt (static_cast<float> (velocity) * kSoftVelocity)) : velocity;
    }
    schedule (channel, key, velocity, isOn, time + delay);
}

void PlayHelper::schedule (int channel, int key, int velocity, bool isOn, juce::int64 time) noexcept
{
    if (numEvents == kMaxEvents)
        return;

    events[static_cast<size_t> (numEvents++)] = {
        time, nextOrder++, static_cast<juce::uint8> (channel), static_cast<juce::uint8> (key), static_cast<juce::uint8> (velocity), isOn};
}

void PlayHelper::sendDue (juce::int64 blockStart, juce::int64 blockEnd) noexcept
{
    const auto isBefore = [] (const Event& a, const Event& b) { return a.time != b.time ? a.time < b.time : a.order < b.order; };
    while (numEvents > 0)
    {
        int first = 0;
        for (int i = 1; i < numEvents; ++i)
        {
            first = isBefore (events[static_cast<size_t> (i)], events[static_cast<size_t> (first)]) ? i : first;
        }
        const Event event = events[static_cast<size_t> (first)];
        if (event.time >= blockEnd)
            return;

        events[static_cast<size_t> (first)] = events[static_cast<size_t> (--numEvents)];
        send (event, static_cast<int> (juce::jmax ((juce::int64) 0, event.time - blockStart)));
    }
}

void PlayHelper::send (const Event& event, int sample) noexcept
{
    juce::uint8& count = sounding[event.channel][event.key];
    const juce::uint8 off[]{static_cast<juce::uint8> (0x80 | event.channel), event.key, event.velocity};
    if (!event.isOn)
    {
        count = count > 0 ? static_cast<juce::uint8> (count - 1) : count;
        if (count == 0)
        {
            output.addEvent (off, 3, sample);
        }
        return;
    }

    if (count > 0)
    {
        output.addEvent (off, 3, sample);
    }
    const juce::uint8 on[]{static_cast<juce::uint8> (0x90 | event.channel), event.key, event.velocity};
    output.addEvent (on, 3, sample);
    count = static_cast<juce::uint8> (juce::jmin (255, count + 1));
}
} // namespace syntra
