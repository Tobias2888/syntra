#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>
#include <optional>
#include <vector>

namespace syntra
{
using SampleRange = juce::Range<int>;

struct NoiseOptions
{
    float strength = 0.6f;
    std::optional<SampleRange> noise;
    bool silencesPauses = false;
};

void silencePart (juce::AudioBuffer<float>& audio, SampleRange range, double sampleRate);
void fadePart (juce::AudioBuffer<float>& audio, SampleRange range, bool isFadeIn);
void reversePart (juce::AudioBuffer<float>& audio, SampleRange range);
float getPeak (const juce::AudioBuffer<float>& audio, SampleRange range);
SampleRange findAudiblePart (const juce::AudioBuffer<float>& audio, double sampleRate);
void removeNoise (juce::AudioBuffer<float>& audio, double sampleRate, const NoiseOptions& options);
juce::AudioBuffer<float> copyPart (const juce::AudioBuffer<float>& audio, SampleRange range);
juce::AudioBuffer<float> convertSound (const juce::AudioBuffer<float>& audio, double fromRate, double toRate, int numChannels);
juce::Result saveSound (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::File& file);

class SoundDocument final
{
public:
    juce::Result load (const juce::File& file);
    void set (juce::AudioBuffer<float> audio, double sampleRate);
    juce::Result save (const juce::File& file) const;

    const juce::AudioBuffer<float>& getAudio() const { return states[current]->audio; }
    double getSampleRate() const { return sampleRate; }
    int getLength() const { return getAudio().getNumSamples(); }
    bool canUndo() const { return current > 0; }
    bool canRedo() const { return current + 1 < states.size(); }
    bool hasChanges() const { return states[current]->number != 0; }
    void undo();
    void redo();

    void remove (SampleRange range);
    void keep (SampleRange range);
    void insert (int position, const juce::AudioBuffer<float>& added, double addedRate);
    void silence (SampleRange range);
    void fade (SampleRange range, bool isFadeIn);
    void changeVolume (SampleRange range, float gain);
    void maximise (SampleRange range);
    void reverse (SampleRange range);
    void removeNoise (const NoiseOptions& options);
    bool trimSilence();

    double mapStart (double sample) const;
    double mapEnd (double sample) const;

private:
    struct Shift
    {
        int start = 0;
        int removed = 0;
        int added = 0;
    };

    struct State
    {
        juce::AudioBuffer<float> audio;
        std::vector<Shift> shifts;
        int number = 0;
    };

    std::unique_ptr<State> copyState() const;
    void push (std::unique_ptr<State> state);
    double map (double sample, bool isEnd) const;
    static void cut (State& state, SampleRange range, double sampleRate);

    std::vector<std::unique_ptr<State>> states = createEmpty();
    static std::vector<std::unique_ptr<State>> createEmpty();
    size_t current = 0;
    int nextNumber = 1;
    double sampleRate = 44100.0;
};
} // namespace syntra
