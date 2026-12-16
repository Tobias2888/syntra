#include "content/StarterKit.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr double kSampleRate = 44100.0;
    constexpr float kOldPeak = 0.85f;
    constexpr float kTwoPi = juce::MathConstants<float>::twoPi;

    class Noise
    {
    public:
        explicit Noise (juce::int64 seed) : random (seed) {}

        float white() { return random.nextFloat() * 2.0f - 1.0f; }

        float bright()
        {
            const float input = white();
            const float first = input - previousInput;
            const float second = first - previousFirst;
            previousInput = input;
            previousFirst = first;
            return second * 0.35f;
        }

        float band (float frequency)
        {
            const float coefficient = 2.0f * std::sin (juce::MathConstants<float>::pi * frequency / static_cast<float> (kSampleRate));
            low += coefficient * middle;
            const float high = white() - low - 0.6f * middle;
            middle += coefficient * high;
            return middle;
        }

    private:
        juce::Random random;
        float previousInput = 0.0f;
        float previousFirst = 0.0f;
        float low = 0.0f;
        float middle = 0.0f;
    };

    struct Drum
    {
        const char* name;
        float seconds;
        float peak;
        std::function<float (float)> render;
    };

    float sweep (float time, float base, float amount, float speed)
    {
        return std::sin (kTwoPi * (base * time + amount / speed * (1.0f - std::exp (-speed * time))));
    }

    float square (float time, float frequency) { return std::sin (kTwoPi * frequency * time) >= 0.0f ? 1.0f : -1.0f; }

    std::vector<Drum> createDrums()
    {
        const std::shared_ptr<Noise> noise = std::make_shared<Noise> (960);
        return {
            {"Kick", 0.5f, 0.85f, [] (float t) { return std::tanh (1.6f * sweep (t, 46.0f, 190.0f, 34.0f) * std::exp (-6.5f * t)); }},
            {"Snare", 0.35f, 0.85f,
             [noise] (float t)
             {
                 return 0.55f * sweep (t, 185.0f, 90.0f, 40.0f) * std::exp (-20.0f * t) +
                        0.6f * noise->band (4200.0f) * std::exp (-15.0f * t);
             }},
            {"Clap", 0.35f, 0.8f,
             [noise] (float t)
             {
                 const float burst = t < 0.03f ? std::exp (-180.0f * std::fmod (t, 0.01f)) : std::exp (-17.0f * (t - 0.03f));
                 return 1.1f * noise->band (1500.0f) * burst;
             }},
            {"Closed Hat", 0.12f, 0.5f, [noise] (float t) { return 0.8f * noise->bright() * std::exp (-55.0f * t); }},
            {"Open Hat", 0.6f, 0.35f, [noise] (float t) { return 0.7f * noise->bright() * std::exp (-8.0f * t); }},
            {"Crash", 1.8f, 0.4f,
             [noise] (float t) { return (0.55f * noise->bright() + 0.25f * noise->band (6500.0f)) * std::exp (-2.6f * t); }},
            {"Tom", 0.6f, 0.7f, [] (float t) { return sweep (t, 92.0f, 70.0f, 18.0f) * std::exp (-6.0f * t); }},
            {"Rim", 0.1f, 0.6f,
             [] (float t) { return 0.6f * (std::sin (kTwoPi * 1720.0f * t) + std::sin (kTwoPi * 510.0f * t)) * std::exp (-75.0f * t); }},
            {"Cowbell", 0.5f, 0.3f, [] (float t) { return 0.3f * (square (t, 540.0f) + square (t, 800.0f)) * std::exp (-9.0f * t); }},
        };
    }

    juce::AudioBuffer<float> renderDrum (const Drum& drum)
    {
        const int numSamples = juce::roundToInt (static_cast<double> (drum.seconds) * kSampleRate);
        juce::AudioBuffer<float> audio (1, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const float time = static_cast<float> (i / kSampleRate);
            const float fadeOut = juce::jmin (1.0f, static_cast<float> (numSamples - i) / 400.0f);
            audio.setSample (0, i, drum.render (time) * fadeOut);
        }
        return audio;
    }

    juce::MemoryBlock encodeDrum (juce::AudioBuffer<float> audio, float peak)
    {
        const int numSamples = audio.getNumSamples();
        audio.applyGain (peak / juce::jmax (0.001f, audio.getMagnitude (0, numSamples)));

        juce::MemoryBlock data;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (data, false);
        const juce::AudioFormatWriterOptions options =
            juce::AudioFormatWriterOptions().withSampleRate (kSampleRate).withNumChannels (1).withBitsPerSample (24);
        std::unique_ptr<juce::AudioFormatWriter> writer = juce::WavAudioFormat().createWriterFor (stream, options);
        if (writer == nullptr || !writer->writeFromAudioSampleBuffer (audio, 0, numSamples))
            return {};

        writer.reset();
        return data;
    }

    bool writeDrum (const Drum& drum, const juce::File& file)
    {
        const juce::AudioBuffer<float> audio = renderDrum (drum);
        juce::MemoryBlock existing;
        if (file.loadFileAsData (existing) && existing != encodeDrum (audio, kOldPeak))
            return true;

        const juce::MemoryBlock data = encodeDrum (audio, drum.peak);
        return !data.isEmpty() && (existing == data || file.replaceWithData (data.getData(), data.getSize()));
    }
} // namespace

bool createStarterKit (const juce::File& folder)
{
    if (folder.createDirectory().failed())
        return false;

    bool complete = true;
    for (const Drum& drum : createDrums())
    {
        const juce::File file = folder.getChildFile (juce::String (drum.name) + ".wav");
        complete = writeDrum (drum, file) && complete;
    }

    return complete;
}
} // namespace syntra
