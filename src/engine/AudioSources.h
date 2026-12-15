#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include <map>
#include <memory>

namespace syntra
{
using AudioSource = juce::AudioBuffer<float>;

class AudioSources final : public juce::ChangeBroadcaster
{
public:
    struct Request
    {
        juce::File file;
        double sampleRate = 48000.0;
        double speed = 1.0;
        float pitch = 0.0f;
        juce::String owner;
        juce::String algorithm;

        bool isStretched() const;
        juce::String getKey() const;
    };

    AudioSources() = default;
    ~AudioSources() override;

    std::shared_ptr<const AudioSource> get (const Request& request, bool waitUntilReady);

private:
    struct Entry
    {
        std::shared_ptr<const AudioSource> audio;
        bool loading = false;
        bool failed = false;
        juce::uint32 lastUsed = 0;
    };

    std::shared_ptr<const AudioSource> create (const Request& request);
    std::shared_ptr<const AudioSource> store (const juce::String& key, std::shared_ptr<const AudioSource> audio);
    void load (const Request& request);
    void removeUnused();

    juce::CriticalSection lock;
    std::map<juce::String, Entry> entries;
    std::map<juce::String, juce::String> wanted;
    juce::ThreadPool pool{juce::ThreadPoolOptions{}.withThreadName ("Audio clips").withNumberOfThreads (2)};
};
} // namespace syntra
