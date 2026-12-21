#include "instruments/SoundFont.h"

#include <algorithm>

namespace syntra
{
namespace
{
    constexpr float kAttenuationScale = 0.4f;
    constexpr int kRomSample = 0x8000;
    constexpr int kMaximumSampleLength = 48000 * 60;

    enum GeneratorType
    {
        startOffset = 0,
        endOffset = 1,
        loopStartOffset = 2,
        loopEndOffset = 3,
        startCoarseOffset = 4,
        tremoloToPitch = 5,
        vibratoToPitch = 6,
        modulationToPitch = 7,
        filterCutoff = 8,
        filterResonance = 9,
        tremoloToFilter = 10,
        modulationToFilter = 11,
        endCoarseOffset = 12,
        tremoloToVolume = 13,
        panning = 17,
        tremoloDelay = 21,
        tremoloRate = 22,
        vibratoDelay = 23,
        vibratoRate = 24,
        modulationDelay = 25,
        modulationKeyToHold = 31,
        volumeDelay = 33,
        instrumentIndex = 41,
        keyRange = 43,
        velocityRange = 44,
        loopStartCoarseOffset = 45,
        attenuation = 48,
        loopEndCoarseOffset = 50,
        coarseTune = 51,
        fineTune = 52,
        sampleIndex = 53,
        sampleMode = 54,
        scaleTuning = 56,
        exclusiveClass = 57,
        rootKeyOverride = 58
    };

    constexpr std::array<int, 4> kRanges{keyRange, velocityRange, instrumentIndex, sampleIndex};
    constexpr std::array<int, 12> kTimes{tremoloDelay,        vibratoDelay,        modulationDelay,     modulationDelay + 1,
                                         modulationDelay + 2, modulationDelay + 3, modulationDelay + 5, volumeDelay,
                                         volumeDelay + 1,     volumeDelay + 2,     volumeDelay + 3,     volumeDelay + 5};

    float centsToHertz (int cents) { return 8.176f * std::exp2 (static_cast<float> (cents) / 1200.0f); }

    float centsToSeconds (int timecents) { return timecents <= -11950 ? 0.0f : std::exp2 (static_cast<float> (timecents) / 1200.0f); }

    ProgramEnvelope readEnvelope (const std::array<int, 61>& values, int first, int keyToHold, bool isVolume)
    {
        const size_t index = static_cast<size_t> (first);
        ProgramEnvelope envelope;
        envelope.delay = centsToSeconds (values[index]);
        envelope.attack = centsToSeconds (values[index + 1]);
        envelope.hold = centsToSeconds (values[index + 2]);
        envelope.decay = centsToSeconds (values[index + 3]);
        const float sustain = static_cast<float> (juce::jlimit (0, 1440, values[index + 4]));
        envelope.sustain =
            isVolume ? juce::Decibels::decibelsToGain (-sustain * 0.1f, -100.0f) : 1.0f - juce::jmin (1000.0f, sustain) * 0.001f;
        envelope.release = centsToSeconds (values[index + 5]);
        envelope.keyToHold = static_cast<float> (values[static_cast<size_t> (keyToHold)]);
        envelope.keyToDecay = static_cast<float> (values[static_cast<size_t> (keyToHold + 1)]);
        return envelope;
    }
} // namespace

SoundFont::SoundFont (const juce::File& f) : file (f)
{
    juce::FileInputStream stream (file);
    if (!stream.openedOk() || stream.readInt() != juce::ByteOrder::makeInt ('R', 'I', 'F', 'F'))
        return;

    const juce::int64 fileEnd =
        juce::jmin (stream.getTotalLength(), static_cast<juce::int64> (static_cast<juce::uint32> (stream.readInt())) + 8);
    if (stream.readInt() != juce::ByteOrder::makeInt ('s', 'f', 'b', 'k'))
        return;

    juce::int64 presetData = 0;
    juce::int64 presetDataEnd = 0;
    while (stream.getPosition() + 12 <= fileEnd)
    {
        const int id = stream.readInt();
        const juce::int64 size = static_cast<juce::uint32> (stream.readInt());
        const juce::int64 start = stream.getPosition();
        const int kind = id == juce::ByteOrder::makeInt ('L', 'I', 'S', 'T') ? stream.readInt() : 0;
        if (kind == juce::ByteOrder::makeInt ('s', 'd', 't', 'a') && stream.readInt() == juce::ByteOrder::makeInt ('s', 'm', 'p', 'l'))
        {
            audioLength = static_cast<juce::uint32> (stream.readInt()) / 2;
            audioStart = stream.getPosition();
        }
        if (kind == juce::ByteOrder::makeInt ('p', 'd', 't', 'a'))
        {
            presetData = stream.getPosition();
            presetDataEnd = juce::jmin (fileEnd, start + size);
        }
        stream.setPosition (start + size + (size & 1));
    }
    if (audioStart == 0 || presetData == 0)
        return;

    stream.setPosition (presetData);
    juce::MemoryBlock block;
    stream.readIntoMemoryBlock (block, static_cast<std::ptrdiff_t> (presetDataEnd - presetData));
    juce::MemoryInputStream memory (block, false);
    readPresetData (memory, memory.getTotalLength());
}

void SoundFont::readPresetData (juce::InputStream& stream, juce::int64 end)
{
    while (stream.getPosition() + 8 <= end)
    {
        const int id = stream.readInt();
        const juce::int64 size = static_cast<juce::uint32> (stream.readInt());
        const juce::int64 next = stream.getPosition() + size + (size & 1);
        // A damaged size can claim gigabytes: read only the records that are really there
        const juce::int64 available = juce::jlimit<juce::int64> (0, size, end - stream.getPosition());
        const auto repeat = [available] (int recordSize, const std::function<void()>& read)
        {
            for (juce::int64 i = 0; i < available / recordSize; ++i)
            {
                read();
            }
        };
        if (id == juce::ByteOrder::makeInt ('p', 'h', 'd', 'r'))
        {
            repeat (38,
                    [this, &stream]
                    {
                        Preset preset;
                        stream.skipNextBytes (20);
                        preset.program = static_cast<juce::uint16> (stream.readShort());
                        preset.bank = static_cast<juce::uint16> (stream.readShort());
                        preset.firstBag = static_cast<juce::uint16> (stream.readShort());
                        stream.skipNextBytes (12);
                        presets.push_back (preset);
                    });
        }
        else if (id == juce::ByteOrder::makeInt ('i', 'n', 's', 't'))
        {
            repeat (22,
                    [this, &stream]
                    {
                        stream.skipNextBytes (20);
                        instruments.push_back ({static_cast<juce::uint16> (stream.readShort()), 0});
                    });
        }
        else if (id == juce::ByteOrder::makeInt ('p', 'b', 'a', 'g') || id == juce::ByteOrder::makeInt ('i', 'b', 'a', 'g'))
        {
            std::vector<int>& bags = id == juce::ByteOrder::makeInt ('p', 'b', 'a', 'g') ? presetBags : instrumentBags;
            repeat (4,
                    [&bags, &stream]
                    {
                        bags.push_back (static_cast<juce::uint16> (stream.readShort()));
                        stream.skipNextBytes (2);
                    });
        }
        else if (id == juce::ByteOrder::makeInt ('p', 'g', 'e', 'n') || id == juce::ByteOrder::makeInt ('i', 'g', 'e', 'n'))
        {
            std::vector<Generator>& generators =
                id == juce::ByteOrder::makeInt ('p', 'g', 'e', 'n') ? presetGenerators : instrumentGenerators;
            repeat (4,
                    [&generators, &stream]
                    {
                        const int type = static_cast<juce::uint16> (stream.readShort());
                        generators.push_back ({type, stream.readShort()});
                    });
        }
        else if (id == juce::ByteOrder::makeInt ('s', 'h', 'd', 'r'))
        {
            repeat (46,
                    [this, &stream]
                    {
                        stream.skipNextBytes (20);
                        SampleHeader sample;
                        for (juce::int64* value : {&sample.start, &sample.end, &sample.loopStart, &sample.loopEnd})
                        {
                            *value = static_cast<juce::uint32> (stream.readInt());
                        }
                        sample.rate = stream.readInt();
                        sample.key = static_cast<juce::uint8> (stream.readByte());
                        sample.correction = static_cast<juce::int8> (stream.readByte());
                        stream.skipNextBytes (2);
                        sample.type = static_cast<juce::uint16> (stream.readShort());
                        samples.push_back (sample);
                    });
        }
        stream.setPosition (next);
    }

    for (size_t i = 0; i + 1 < presets.size(); ++i)
    {
        presets[i].endBag = presets[i + 1].firstBag;
    }
    for (size_t i = 0; i + 1 < instruments.size(); ++i)
    {
        instruments[i].endBag = instruments[i + 1].firstBag;
    }
    if (!presets.empty())
    {
        presets.pop_back();
    }
    if (!instruments.empty())
    {
        instruments.pop_back();
    }
}

SoundFont::Generators SoundFont::applyBag (const std::vector<int>& bags, const std::vector<Generator>& generators, int bag, Generators zone)
{
    if (bag < 0 || bag + 1 >= static_cast<int> (bags.size()))
        return zone;

    const int end = juce::jmin (bags[static_cast<size_t> (bag + 1)], static_cast<int> (generators.size()));
    for (int i = bags[static_cast<size_t> (bag)]; i < end; ++i)
    {
        const Generator& generator = generators[static_cast<size_t> (i)];
        if (juce::isPositiveAndBelow (generator.type, kNumGenerators))
        {
            zone.values[static_cast<size_t> (generator.type)] = generator.amount;
            zone.given[static_cast<size_t> (generator.type)] = true;
        }
    }
    return zone;
}

std::shared_ptr<SampleProgram> SoundFont::load (int bank, int program) const
{
    const std::vector<Preset>::const_iterator preset = std::find_if (presets.begin(), presets.end(), [bank, program] (const Preset& item)
                                                                     { return item.bank == bank && item.program == program; });
    juce::FileInputStream stream (file);
    if (preset == presets.end() || !stream.openedOk())
        return nullptr;

    const std::shared_ptr<SampleProgram> loaded = std::make_shared<SampleProgram>();
    AudioCache audio;
    Generators presetGlobal;
    for (int bag = preset->firstBag; bag < preset->endBag; ++bag)
    {
        const Generators presetZone = applyBag (presetBags, presetGenerators, bag, presetGlobal);
        if (!presetZone.given[instrumentIndex])
        {
            presetGlobal = bag == preset->firstBag ? presetZone : presetGlobal;
            continue;
        }

        const int index = static_cast<juce::uint16> (presetZone.values[instrumentIndex]);
        if (!juce::isPositiveAndBelow (index, static_cast<int> (instruments.size())))
            continue;

        const Instrument& instrument = instruments[static_cast<size_t> (index)];
        Generators global;
        for (const int type : kTimes)
        {
            global.values[static_cast<size_t> (type)] = -12000;
        }
        global.values[filterCutoff] = 13500;
        global.values[scaleTuning] = 100;
        global.values[rootKeyOverride] = -1;
        for (int inner = instrument.firstBag; inner < instrument.endBag; ++inner)
        {
            const Generators zone = applyBag (instrumentBags, instrumentGenerators, inner, global);
            if (zone.given[sampleIndex])
            {
                addRegion (zone, presetZone, stream, audio, *loaded);
            }
            else if (inner == instrument.firstBag)
            {
                global = zone;
            }
        }
    }
    return loaded->regions.empty() ? nullptr : loaded;
}

std::shared_ptr<const juce::AudioBuffer<float>> SoundFont::readAudio (int sample, juce::InputStream& stream, AudioCache& audio) const
{
    const AudioCache::const_iterator found = audio.find (sample);
    if (found != audio.end())
        return found->second;

    const SampleHeader& header = samples[static_cast<size_t> (sample)];
    const juce::int64 length = juce::jmin (header.end, audioLength) - header.start;
    if (length <= 0 || length > kMaximumSampleLength || (header.type & kRomSample) != 0)
        return nullptr;

    std::vector<juce::int16> raw (static_cast<size_t> (length));
    stream.setPosition (audioStart + header.start * 2);
    const int bytes = static_cast<int> (length * 2);
    if (stream.read (raw.data(), bytes) != bytes)
        return nullptr;

    const std::shared_ptr<juce::AudioBuffer<float>> buffer = std::make_shared<juce::AudioBuffer<float>> (1, static_cast<int> (length));
    float* output = buffer->getWritePointer (0);
    for (size_t i = 0; i < raw.size(); ++i)
    {
        output[i] = static_cast<float> (static_cast<juce::int16> (juce::ByteOrder::swapIfBigEndian (static_cast<juce::uint16> (raw[i])))) /
                    32768.0f;
    }
    audio[sample] = buffer;
    return buffer;
}

void SoundFont::addRegion (const Generators& instrument, const Generators& preset, juce::InputStream& stream, AudioCache& audio,
                           SampleProgram& program) const
{
    const int sample = static_cast<juce::uint16> (instrument.values[sampleIndex]);
    if (!juce::isPositiveAndBelow (sample, static_cast<int> (samples.size())))
        return;

    std::array<int, kNumGenerators> values = instrument.values;
    for (size_t i = 0; i < values.size(); ++i)
    {
        if (preset.given[i] && std::find (kRanges.begin(), kRanges.end(), static_cast<int> (i)) == kRanges.end())
        {
            values[i] += preset.values[i];
        }
    }

    SampleRegion region;
    for (const Generators* zone : {&instrument, &preset})
    {
        if (zone->given[keyRange])
        {
            region.lowKey = juce::jmax (region.lowKey, zone->values[keyRange] & 0xff);
            region.highKey = juce::jmin (region.highKey, (zone->values[keyRange] >> 8) & 0xff);
        }
        if (zone->given[velocityRange])
        {
            region.lowVelocity = juce::jmax (region.lowVelocity, zone->values[velocityRange] & 0xff);
            region.highVelocity = juce::jmin (region.highVelocity, (zone->values[velocityRange] >> 8) & 0xff);
        }
    }
    if (region.lowKey > region.highKey || region.lowVelocity > region.highVelocity)
        return;

    region.audio = readAudio (sample, stream, audio);
    if (region.audio == nullptr)
        return;

    const SampleHeader& header = samples[static_cast<size_t> (sample)];
    const double length = region.audio->getNumSamples();
    const auto offset = [&values] (int fine, int coarse)
    { return static_cast<double> (values[static_cast<size_t> (fine)] + values[static_cast<size_t> (coarse)] * 32768); };
    region.sampleRate = juce::jmax (1000, header.rate);
    region.start = juce::jlimit (0.0, length - 1.0, offset (startOffset, startCoarseOffset));
    region.end = juce::jlimit (region.start + 1.0, length, length + offset (endOffset, endCoarseOffset));
    region.loopStart = static_cast<double> (header.loopStart - header.start) + offset (loopStartOffset, loopStartCoarseOffset);
    region.loopEnd = static_cast<double> (header.loopEnd - header.start) + offset (loopEndOffset, loopEndCoarseOffset);
    const int mode = values[sampleMode] & 3;
    const bool canLoop = region.loopStart >= 0.0 && region.loopEnd <= length && region.loopEnd - region.loopStart >= 8.0;
    region.loop =
        !canLoop || (mode & 1) == 0 ? SampleRegion::Loop::None : (mode == 3 ? SampleRegion::Loop::WhileHeld : SampleRegion::Loop::Always);

    const int key = values[rootKeyOverride] >= 0 ? values[rootKeyOverride] : (header.key <= 127 ? header.key : 60);
    const float tuning = static_cast<float> (values[coarseTune]) + static_cast<float> (values[fineTune] + header.correction) * 0.01f;
    region.keyScale = static_cast<float> (values[scaleTuning]) * 0.01f;
    region.rootKey = static_cast<float> (key) - (region.keyScale > 0.01f ? tuning / region.keyScale : 0.0f);
    region.gain =
        juce::Decibels::decibelsToGain (-static_cast<float> (juce::jlimit (0, 1440, values[attenuation])) * 0.1f * kAttenuationScale);
    const float angle =
        (static_cast<float> (juce::jlimit (-500, 500, values[panning])) * 0.001f + 0.5f) * juce::MathConstants<float>::halfPi;
    region.left = std::cos (angle);
    region.right = std::sin (angle);
    region.chokeGroup = values[exclusiveClass];

    region.volume = readEnvelope (values, volumeDelay, volumeDelay + 6, true);
    region.modulation = readEnvelope (values, modulationDelay, modulationKeyToHold, false);
    region.modulationToPitch = static_cast<float> (values[modulationToPitch]);
    region.modulationToFilter = static_cast<float> (values[modulationToFilter]);
    region.filterFrequency = values[filterCutoff] >= 13500 ? 20000.0f : centsToHertz (juce::jmax (1500, values[filterCutoff]));
    region.filterResonance = static_cast<float> (juce::jlimit (0, 960, values[filterResonance])) * 0.1f;
    region.vibratoDelay = centsToSeconds (values[vibratoDelay]);
    region.vibratoRate = centsToHertz (values[vibratoRate]);
    region.vibratoToPitch = static_cast<float> (values[vibratoToPitch]);
    region.tremoloDelay = centsToSeconds (values[tremoloDelay]);
    region.tremoloRate = centsToHertz (values[tremoloRate]);
    region.tremoloToPitch = static_cast<float> (values[tremoloToPitch]);
    region.tremoloToFilter = static_cast<float> (values[tremoloToFilter]);
    region.tremoloToVolume = static_cast<float> (values[tremoloToVolume]) * 0.1f;
    program.lowestKey = juce::jmin (program.lowestKey, region.lowKey);
    program.highestKey = juce::jmax (program.highestKey, region.highKey);
    program.regions.push_back (std::move (region));
}
} // namespace syntra
