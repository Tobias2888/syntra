#include "engine/AudioSources.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <signalsmith-stretch.h>

#include <algorithm>
#include <cmath>

namespace syntra
{
namespace
{
    constexpr double kDrumBlockSeconds = 0.04;
    constexpr double kMaximumSeconds = 60.0 * 30.0;
    constexpr size_t kMaximumBytes = (size_t) 1024 * 1024 * 1024;

    std::shared_ptr<const AudioSource> readFile (const juce::File& file, double sampleRate)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
            return nullptr;

        const double longest = reader->sampleRate * kMaximumSeconds;
        const int numSamples = (int) juce::jmin ((double) reader->lengthInSamples, longest);
        std::shared_ptr<AudioSource> audio = std::make_shared<AudioSource> (2, numSamples);
        reader->read (audio.get(), 0, numSamples, 0, true, true);
        if (reader->numChannels == 1)
        {
            audio->copyFrom (1, 0, *audio, 0, 0, numSamples);
        }

        const double ratio = reader->sampleRate / sampleRate;
        if (std::abs (ratio - 1.0) < 1.0e-9)
            return audio;

        const int numConverted = juce::jmax (1, (int) std::floor (numSamples / ratio));
        std::shared_ptr<AudioSource> converted = std::make_shared<AudioSource> (2, numConverted);
        for (int channel = 0; channel < 2; ++channel)
        {
            juce::WindowedSincInterpolator interpolator;
            interpolator.process (ratio, audio->getReadPointer (channel), converted->getWritePointer (channel), numConverted, numSamples,
                                  0);
        }
        return converted;
    }

    std::shared_ptr<const AudioSource> stretch (const AudioSource& source, double sampleRate, double speed, float pitch,
                                                const juce::String& algorithm)
    {
        signalsmith::stretch::SignalsmithStretch<float> stretcher (1);
        stretcher.presetDefault (2, (float) sampleRate);
        if (algorithm == "transient")
        {
            stretcher.configure (2, (int) (sampleRate * kDrumBlockSeconds), (int) (sampleRate * kDrumBlockSeconds / 4.0));
        }
        if (algorithm == "speech")
        {
            stretcher.setFormantFactor (1.0f, true);
        }
        stretcher.setTransposeSemitones (pitch);

        const int padding = stretcher.outputSeekLength ((float) speed) + (int) sampleRate / 10;
        const int numInput = source.getNumSamples() + padding;
        AudioSource input (2, numInput);
        input.clear();
        for (int channel = 0; channel < 2; ++channel)
        {
            input.copyFrom (channel, 0, source, channel, 0, source.getNumSamples());
        }

        std::shared_ptr<AudioSource> output = std::make_shared<AudioSource> (2, juce::jmax (1, juce::roundToInt (numInput / speed)));
        output->clear();
        if (!stretcher.exact (input.getArrayOfReadPointers(), numInput, output->getArrayOfWritePointers(), output->getNumSamples()))
            return nullptr;

        output->setSize (2, juce::jlimit (1, output->getNumSamples(), juce::roundToInt (source.getNumSamples() / speed)), true);
        return output;
    }
} // namespace

bool AudioSources::Request::isStretched() const { return std::abs (speed - 1.0) > 1.0e-6 || std::abs (pitch) > 1.0e-4f; }

juce::String AudioSources::Request::getKey() const
{
    const juce::String base = file.getFullPathName() + "|" + juce::String (file.getLastModificationTime().toMilliseconds()) + "|" +
                              juce::String (juce::roundToInt (sampleRate));
    return isStretched() ? base + "|" + juce::String (speed, 5) + "|" + juce::String (pitch, 3) + "|" + algorithm : base;
}

AudioSources::~AudioSources() { pool.removeAllJobs (true, -1); }

std::shared_ptr<const AudioSource> AudioSources::get (const Request& request, bool waitUntilReady)
{
    const juce::String key = request.getKey();
    {
        const juce::ScopedLock sl (lock);
        Entry& entry = entries[key];
        entry.lastUsed = juce::Time::getMillisecondCounter();
        if (entry.audio != nullptr || entry.failed)
            return entry.audio;

        if (!waitUntilReady)
        {
            if (request.isStretched())
            {
                wanted[request.owner] = key;
            }
            if (!std::exchange (entry.loading, true))
            {
                pool.addJob ([this, request] { load (request); });
            }
            return nullptr;
        }
    }

    return store (key, create (request));
}

void AudioSources::load (const Request& request)
{
    const juce::String key = request.getKey();
    if (request.isStretched())
    {
        const juce::ScopedLock sl (lock);
        const bool isWanted = std::any_of (wanted.begin(), wanted.end(),
                                           [&key] (const std::pair<const juce::String, juce::String>& item) { return item.second == key; });
        if (!isWanted)
        {
            entries.erase (key);
            return;
        }
    }

    store (key, create (request));
    sendChangeMessage();
}

std::shared_ptr<const AudioSource> AudioSources::create (const Request& request)
{
    if (!request.isStretched())
        return readFile (request.file, request.sampleRate);

    Request original = request;
    original.speed = 1.0;
    original.pitch = 0.0f;
    const std::shared_ptr<const AudioSource> source = get (original, true);
    return source != nullptr ? stretch (*source, request.sampleRate, request.speed, request.pitch, request.algorithm) : nullptr;
}

std::shared_ptr<const AudioSource> AudioSources::store (const juce::String& key, std::shared_ptr<const AudioSource> audio)
{
    const juce::ScopedLock sl (lock);
    Entry& entry = entries[key];
    entry.loading = false;
    entry.failed = audio == nullptr;
    entry.lastUsed = juce::Time::getMillisecondCounter();
    entry.audio = std::move (audio);
    const std::shared_ptr<const AudioSource> result = entry.audio;
    removeUnused();
    return result;
}

void AudioSources::removeUnused()
{
    size_t bytes = 0;
    for (const std::pair<const juce::String, Entry>& item : entries)
    {
        bytes += item.second.audio != nullptr ? (size_t) item.second.audio->getNumSamples() * 2 * sizeof (float) : 0;
    }

    while (bytes > kMaximumBytes)
    {
        std::map<juce::String, Entry>::iterator oldest = entries.end();
        for (std::map<juce::String, Entry>::iterator it = entries.begin(); it != entries.end(); ++it)
        {
            const bool unused = it->second.audio != nullptr && it->second.audio.use_count() == 1;
            if (unused && (oldest == entries.end() || it->second.lastUsed < oldest->second.lastUsed))
            {
                oldest = it;
            }
        }
        if (oldest == entries.end())
            return;

        bytes -= (size_t) oldest->second.audio->getNumSamples() * 2 * sizeof (float);
        entries.erase (oldest);
    }
}
} // namespace syntra
