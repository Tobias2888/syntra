#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>
#include <map>
#include <memory>

namespace syntra
{
class Waveforms final : private juce::ChangeListener
{
public:
    explicit Waveforms (std::function<void()> onLoaded);
    ~Waveforms() override;

    bool isMissing (const juce::String& path);
    void paint (juce::Graphics& g, const juce::String& path, juce::Rectangle<int> area, double startSeconds, double endSeconds, float zoom);

private:
    struct Entry
    {
        std::unique_ptr<juce::AudioThumbnail> thumbnail;
        bool missing = false;
    };

    Entry& getEntry (const juce::String& path);
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    std::function<void()> onLoaded;
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache cache{32};
    std::map<juce::String, Entry> entries;
};
} // namespace syntra
