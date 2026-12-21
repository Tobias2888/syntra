#include "instruments/KeySounds.h"

#include "instruments/MovedSounds.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr double kMaximumSeconds = 60.0;
    constexpr float kReleaseSeconds = 0.15f;
    constexpr float kProgramGain = 2.0f;
    const juce::Identifier kNameProperty ("keySoundsName");
    const juce::Identifier kPlaysToEndProperty ("playsToEnd");
    const juce::Identifier kTranspositionProperty ("transposition");

    struct LoadedSound
    {
        std::shared_ptr<const juce::AudioBuffer<float>> audio;
        double sampleRate = 44100.0;
    };

    LoadedSound loadSound (juce::AudioFormatManager& formats, const juce::String& path)
    {
        const juce::File file = juce::File::isAbsolutePath (path) ? findMovedSound (juce::File (path)) : juce::File();
        const std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
            return {};

        const double maximum = reader->sampleRate * kMaximumSeconds;
        const int numSamples = static_cast<int> (juce::jmin (static_cast<double> (reader->lengthInSamples), maximum));
        const int numChannels = juce::jmin (2, static_cast<int> (reader->numChannels));
        const std::shared_ptr<juce::AudioBuffer<float>> audio = std::make_shared<juce::AudioBuffer<float>> (numChannels, numSamples);
        reader->read (audio.get(), 0, numSamples, 0, true, numChannels > 1);
        return {audio, reader->sampleRate};
    }
} // namespace

bool KeySounds::isEmpty() const
{
    return std::all_of (files.begin(), files.end(), [] (const juce::String& file) { return file.isEmpty(); });
}

std::optional<int> KeySounds::findSource (int key) const
{
    const int wanted = key % kNumKeys;
    for (int distance = 0; distance <= kNumKeys / 2; ++distance)
    {
        for (const int index : {wanted - distance, wanted + distance})
        {
            const int wrapped = (index + kNumKeys) % kNumKeys;
            if (files[static_cast<size_t> (wrapped)].isNotEmpty())
                return wrapped;
        }
    }
    return std::nullopt;
}

std::shared_ptr<const SampleProgram> KeySounds::load() const
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::array<LoadedSound, kNumKeys> sounds;
    KeySounds available = *this;
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        sounds[i] = loadSound (formats, files[i]);
        available.files[i] = sounds[i].audio != nullptr ? files[i] : juce::String();
    }

    const std::shared_ptr<SampleProgram> program = std::make_shared<SampleProgram>();
    program->gain = kProgramGain;
    program->lowestKey = 0;
    program->highestKey = 127;
    for (int key = 0; key < 128; ++key)
    {
        const std::optional<int> source = available.findSource (key);
        if (!source.has_value())
            break;

        const LoadedSound& sound = sounds[static_cast<size_t> (*source)];
        SampleRegion region;
        region.audio = sound.audio;
        region.sampleRate = sound.sampleRate;
        region.lowKey = key;
        region.highKey = key;
        region.rootKey = static_cast<float> (kLowestKey + *source);
        region.end = sound.audio->getNumSamples();
        region.volume.release = kReleaseSeconds;
        region.playsToEnd = playsToEnd;
        program->regions.push_back (std::move (region));
        if (playsToEnd)
        {
            program->tailSeconds = juce::jmax (program->tailSeconds, sound.audio->getNumSamples() / sound.sampleRate);
        }
    }
    return program;
}

void KeySounds::store (juce::ValueTree& tree) const
{
    tree.setProperty (kNameProperty, name, nullptr);
    tree.setProperty (kPlaysToEndProperty, playsToEnd, nullptr);
    tree.setProperty (kTranspositionProperty, transposition, nullptr);
    for (int i = 0; i < kNumKeys; ++i)
    {
        const juce::String& file = files[static_cast<size_t> (i)];
        if (file.isNotEmpty())
        {
            tree.setProperty (getFileProperty (i), file, nullptr);
        }
    }
}

std::optional<KeySounds> KeySounds::restore (const juce::ValueTree& tree)
{
    if (!tree.hasProperty (kNameProperty))
        return std::nullopt;

    KeySounds sounds;
    sounds.name = tree[kNameProperty].toString();
    sounds.playsToEnd = tree[kPlaysToEndProperty];
    sounds.transposition = tree[kTranspositionProperty];
    for (int i = 0; i < kNumKeys; ++i)
    {
        sounds.files[static_cast<size_t> (i)] = tree[getFileProperty (i)].toString();
    }
    return sounds;
}
} // namespace syntra
