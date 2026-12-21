#include "ui/SoundEdits.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace syntra
{
namespace
{
    constexpr double kEdgeSeconds = 0.003;
    constexpr double kLongestSeconds = 20.0 * 60.0;
    constexpr size_t kHistoryBytes = 512 * 1024 * 1024;
    constexpr float kLoudestPeak = 0.97f;
    constexpr float kSilentLevel = 0.002f;
    constexpr double kKeptBefore = 0.002;
    constexpr double kKeptAfter = 0.02;

    constexpr int kFftOrder = 11;
    constexpr int kFftSize = 1 << kFftOrder;
    constexpr int kHop = kFftSize / 4;
    constexpr int kNumBins = kFftSize / 2 + 1;
    constexpr float kEmptyPower = 1.0e-9f;
    constexpr float kQuietFrames = 0.1f;
    constexpr float kRelease = 0.6f;

    constexpr double kBlockSeconds = 0.01;
    constexpr double kHoldSeconds = 0.06;
    constexpr double kShortestPause = 0.12;
    constexpr float kPauseFactor = 2.5f;
    constexpr float kHighestPauseLevel = 0.05f;

    int toSamples (double seconds, double sampleRate) { return juce::roundToInt (seconds * sampleRate); }

    SampleRange limit (SampleRange range, const juce::AudioBuffer<float>& audio)
    {
        return range.getIntersectionWith ({0, audio.getNumSamples()});
    }

    bool isLoud (const juce::AudioBuffer<float>& audio, int sample)
    {
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        {
            if (std::abs (audio.getSample (channel, sample)) > kSilentLevel)
                return true;
        }
        return false;
    }

    class Spectra
    {
    public:
        explicit Spectra (const juce::AudioBuffer<float>& audio)
            : numFrames ((audio.getNumSamples() + kFftSize) / kHop + 1), padded (audio.getNumChannels(), (numFrames - 1) * kHop + kFftSize)
        {
            padded.clear();
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            {
                padded.copyFrom (channel, kFftSize - kHop, audio, channel, 0, audio.getNumSamples());
            }
            for (size_t i = 0; i < window.size(); ++i)
            {
                window[i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (i) / kFftSize);
            }
        }

        int getNumFrames() const { return numFrames; }

        const std::vector<float>& transform (int channel, int frame)
        {
            const float* source = padded.getReadPointer (channel, frame * kHop);
            std::ranges::fill (data, 0.0f);
            for (size_t i = 0; i < window.size(); ++i)
            {
                data[i] = source[i] * window[i];
            }
            fft.performRealOnlyForwardTransform (data.data());
            return data;
        }

        std::vector<float> getPower (int frame)
        {
            std::vector<float> power (kNumBins, 0.0f);
            for (int channel = 0; channel < padded.getNumChannels(); ++channel)
            {
                const std::vector<float>& bins = transform (channel, frame);
                for (size_t bin = 0; bin < power.size(); ++bin)
                {
                    power[bin] += bins[2 * bin] * bins[2 * bin] + bins[2 * bin + 1] * bins[2 * bin + 1];
                }
            }
            return power;
        }

        void apply (int channel, int frame, const std::vector<float>& gains, juce::AudioBuffer<float>& output)
        {
            transform (channel, frame);
            for (size_t bin = 0; bin < static_cast<size_t> (kFftSize); ++bin)
            {
                const float gain = gains[bin < gains.size() ? bin : static_cast<size_t> (kFftSize) - bin];
                data[2 * bin] *= gain;
                data[2 * bin + 1] *= gain;
            }
            fft.performRealOnlyInverseTransform (data.data());
            float* target = output.getWritePointer (channel, frame * kHop);
            for (size_t i = 0; i < window.size(); ++i)
            {
                target[i] += data[i] * window[i] / 1.5f;
            }
        }

        juce::AudioBuffer<float> createOutput() const
        {
            juce::AudioBuffer<float> output (padded.getNumChannels(), padded.getNumSamples());
            output.clear();
            return output;
        }

    private:
        int numFrames;
        juce::AudioBuffer<float> padded;
        juce::dsp::FFT fft{kFftOrder};
        std::array<float, kFftSize> window{};
        std::vector<float> data = std::vector<float> (kFftSize * 2, 0.0f);
    };

    std::vector<int> findNoiseFrames (const std::vector<float>& levels, const std::optional<SampleRange>& noise)
    {
        std::vector<int> frames;
        for (int frame = 0; frame < static_cast<int> (levels.size()); ++frame)
        {
            const int start = frame * kHop - (kFftSize - kHop);
            const bool isInside = !noise.has_value() || (start >= noise->getStart() && start + kFftSize <= noise->getEnd());
            if (isInside && levels[static_cast<size_t> (frame)] > kEmptyPower)
            {
                frames.push_back (frame);
            }
        }
        if (noise.has_value())
            return frames.empty() ? findNoiseFrames (levels, std::nullopt) : frames;

        std::ranges::sort (frames, {}, [&levels] (int frame) { return levels[static_cast<size_t> (frame)]; });
        const size_t numQuiet = static_cast<size_t> (std::ceil (static_cast<float> (frames.size()) * kQuietFrames));
        frames.resize (juce::jmin (frames.size(), numQuiet));
        return frames;
    }

    std::vector<float> smoothBins (const std::vector<float>& gains)
    {
        std::vector<float> smooth (gains);
        for (size_t bin = 1; bin + 1 < gains.size(); ++bin)
        {
            smooth[bin] = 0.25f * gains[bin - 1] + 0.5f * gains[bin] + 0.25f * gains[bin + 1];
        }
        return smooth;
    }

    std::vector<float> getBlockLevels (const juce::AudioBuffer<float>& audio, int blockSize)
    {
        std::vector<float> levels;
        for (int start = 0; start < audio.getNumSamples(); start += blockSize)
        {
            const int size = juce::jmin (blockSize, audio.getNumSamples() - start);
            float level = 0.0f;
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            {
                level = juce::jmax (level, audio.getRMSLevel (channel, start, size));
            }
            levels.push_back (level);
        }
        return levels;
    }

    void silencePauses (juce::AudioBuffer<float>& audio, double sampleRate)
    {
        const int blockSize = juce::jmax (1, toSamples (kBlockSeconds, sampleRate));
        const std::vector<float> levels = getBlockLevels (audio, blockSize);
        std::vector<float> sorted;
        std::ranges::copy_if (levels, std::back_inserter (sorted), [] (float level) { return level > 0.0f; });
        if (sorted.empty())
            return;

        std::ranges::sort (sorted);
        const float quiet = sorted[static_cast<size_t> (static_cast<float> (sorted.size() - 1) * kQuietFrames)];
        const float threshold = juce::jmin (quiet * kPauseFactor, sorted.back() * kHighestPauseLevel);
        const int hold = toSamples (kHoldSeconds, sampleRate);
        const int numBlocks = static_cast<int> (levels.size());
        int first = 0;
        while (first < numBlocks)
        {
            if (levels[static_cast<size_t> (first)] > threshold)
            {
                ++first;
                continue;
            }

            int last = first;
            while (last < numBlocks && levels[static_cast<size_t> (last)] <= threshold)
            {
                ++last;
            }
            const int start = first == 0 ? 0 : first * blockSize + hold;
            const int end = last == numBlocks ? audio.getNumSamples() : last * blockSize - blockSize;
            if (end - start >= toSamples (kShortestPause, sampleRate))
            {
                silencePart (audio, {start, end}, sampleRate);
            }
            first = last;
        }
    }
} // namespace

void silencePart (juce::AudioBuffer<float>& audio, SampleRange range, double sampleRate)
{
    const SampleRange part = limit (range, audio);
    const int edge = juce::jmin (toSamples (kEdgeSeconds, sampleRate), part.getLength() / 2);
    const int start = part.getStart() == 0 ? 0 : part.getStart() + edge;
    const int end = part.getEnd() == audio.getNumSamples() ? part.getEnd() : part.getEnd() - edge;
    if (start > part.getStart())
    {
        audio.applyGainRamp (part.getStart(), edge, 1.0f, 0.0f);
    }
    audio.clear (start, end - start);
    if (end < part.getEnd())
    {
        audio.applyGainRamp (end, edge, 0.0f, 1.0f);
    }
}

void fadePart (juce::AudioBuffer<float>& audio, SampleRange range, bool isFadeIn)
{
    const SampleRange part = limit (range, audio);
    audio.applyGainRamp (part.getStart(), part.getLength(), isFadeIn ? 0.0f : 1.0f, isFadeIn ? 1.0f : 0.0f);
}

void reversePart (juce::AudioBuffer<float>& audio, SampleRange range)
{
    const SampleRange part = limit (range, audio);
    audio.reverse (part.getStart(), part.getLength());
}

float getPeak (const juce::AudioBuffer<float>& audio, SampleRange range)
{
    const SampleRange part = limit (range, audio);
    return part.isEmpty() ? 0.0f : audio.getMagnitude (part.getStart(), part.getLength());
}

SampleRange findAudiblePart (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    int first = 0;
    int last = audio.getNumSamples();
    while (first < last && !isLoud (audio, first))
    {
        ++first;
    }
    while (last > first && !isLoud (audio, last - 1))
    {
        --last;
    }
    if (first == last)
        return {};

    return limit ({first - toSamples (kKeptBefore, sampleRate), last + toSamples (kKeptAfter, sampleRate)}, audio);
}

void removeNoise (juce::AudioBuffer<float>& audio, double sampleRate, const NoiseOptions& options)
{
    if (audio.getNumSamples() == 0)
        return;

    Spectra spectra (audio);
    std::vector<float> levels;
    for (int frame = 0; frame < spectra.getNumFrames(); ++frame)
    {
        const std::vector<float> power = spectra.getPower (frame);
        levels.push_back (std::accumulate (power.begin(), power.end(), 0.0f));
    }
    const std::vector<int> noiseFrames = findNoiseFrames (levels, options.noise);
    std::vector<float> noise (kNumBins, 0.0f);
    for (const int frame : noiseFrames)
    {
        const std::vector<float> power = spectra.getPower (frame);
        for (size_t bin = 0; bin < noise.size(); ++bin)
        {
            noise[bin] += power[bin] / static_cast<float> (noiseFrames.size());
        }
    }

    const float strength = juce::jlimit (0.0f, 1.0f, options.strength);
    const float reach = 1.0f + 5.0f * strength;
    const float floor = juce::Decibels::decibelsToGain (-36.0f * strength);
    juce::AudioBuffer<float> output = spectra.createOutput();
    std::vector<float> gains (kNumBins, floor);
    std::vector<float> before = spectra.getPower (0);
    std::vector<float> here = before;
    for (int frame = 0; frame < spectra.getNumFrames(); ++frame)
    {
        std::vector<float> after = spectra.getPower (juce::jmin (spectra.getNumFrames() - 1, frame + 1));
        for (size_t bin = 0; bin < gains.size(); ++bin)
        {
            const float power = 0.25f * before[bin] + 0.5f * here[bin] + 0.25f * after[bin];
            const float wanted = juce::jmax (floor, 1.0f - reach * noise[bin] / juce::jmax (kEmptyPower, power));
            gains[bin] = juce::jmax (wanted, gains[bin] * kRelease);
        }
        const std::vector<float> smooth = smoothBins (gains);
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        {
            spectra.apply (channel, frame, smooth, output);
        }
        before = std::move (here);
        here = std::move (after);
    }
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        audio.copyFrom (channel, 0, output, channel, kFftSize - kHop, audio.getNumSamples());
    }
    if (options.silencesPauses)
    {
        silencePauses (audio, sampleRate);
    }
}

juce::AudioBuffer<float> copyPart (const juce::AudioBuffer<float>& audio, SampleRange range)
{
    const SampleRange part = limit (range, audio);
    juce::AudioBuffer<float> copy (audio.getNumChannels(), part.getLength());
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        copy.copyFrom (channel, 0, audio, channel, part.getStart(), part.getLength());
    }
    return copy;
}

juce::AudioBuffer<float> convertSound (const juce::AudioBuffer<float>& audio, double fromRate, double toRate, int numChannels)
{
    const double ratio = fromRate / toRate;
    const bool isSameRate = std::abs (ratio - 1.0) < 1.0e-9;
    const int length = isSameRate ? audio.getNumSamples() : static_cast<int> (std::floor (audio.getNumSamples() / ratio));
    juce::AudioBuffer<float> converted (numChannels, length);
    if (audio.getNumChannels() == 0 || length == 0)
    {
        converted.clear();
        return converted;
    }

    for (int channel = 0; channel < numChannels; ++channel)
    {
        const float* source = audio.getReadPointer (juce::jmin (channel, audio.getNumChannels() - 1));
        if (isSameRate)
        {
            converted.copyFrom (channel, 0, source, length);
            continue;
        }

        juce::LagrangeInterpolator interpolator;
        interpolator.process (ratio, source, converted.getWritePointer (channel), length, audio.getNumSamples(), 0);
    }
    return converted;
}

std::vector<std::unique_ptr<SoundDocument::State>> SoundDocument::createEmpty()
{
    std::vector<std::unique_ptr<State>> empty;
    empty.push_back (std::make_unique<State>());
    return empty;
}

juce::Result SoundDocument::load (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return juce::Result::fail ("The sound could not be opened");
    if (static_cast<double> (reader->lengthInSamples) / reader->sampleRate > kLongestSeconds)
        return juce::Result::fail ("The sound is too long to edit (20 minutes at most)");

    const int length = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> audio (juce::jlimit (1, 2, static_cast<int> (reader->numChannels)), length);
    if (!reader->read (&audio, 0, length, 0, true, true))
        return juce::Result::fail ("The sound could not be opened");

    set (std::move (audio), reader->sampleRate);
    return juce::Result::ok();
}

void SoundDocument::set (juce::AudioBuffer<float> audio, double rate)
{
    states = createEmpty();
    states.front()->audio = std::move (audio);
    current = 0;
    nextNumber = 1;
    sampleRate = rate;
}

juce::Result SoundDocument::save (const juce::File& file) const { return saveSound (getAudio(), sampleRate, file); }

juce::Result saveSound (const juce::AudioBuffer<float>& audio, double sampleRate, const juce::File& file)
{
    const juce::Result failure = juce::Result::fail ("The sound could not be saved");
    if (file.getParentDirectory().createDirectory().failed())
        return failure;

    const juce::TemporaryFile temporary (file);
    {
        std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream();
        if (stream == nullptr)
            return failure;

        const bool isClipping = getPeak (audio, {0, audio.getNumSamples()}) > 1.0f;
        juce::WavAudioFormat format;
        const juce::AudioFormatWriterOptions options =
            juce::AudioFormatWriterOptions()
                .withSampleRate (sampleRate)
                .withNumChannels (audio.getNumChannels())
                .withBitsPerSample (isClipping ? 32 : 24)
                .withSampleFormat (isClipping ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                              : juce::AudioFormatWriterOptions::SampleFormat::integral);
        const std::unique_ptr<juce::AudioFormatWriter> writer = format.createWriterFor (stream, options);
        if (writer == nullptr || !writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()) || !writer->flush())
            return failure;
    }
    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok() : failure;
}

void SoundDocument::undo() { current -= canUndo() ? 1 : 0; }

void SoundDocument::redo() { current += canRedo() ? 1 : 0; }

std::unique_ptr<SoundDocument::State> SoundDocument::copyState() const { return std::make_unique<State> (*states[current]); }

void SoundDocument::push (std::unique_ptr<State> state)
{
    state->number = nextNumber++;
    states.resize (current + 1);
    states.push_back (std::move (state));
    current = states.size() - 1;

    size_t bytes = 0;
    size_t first = states.size();
    while (first > 0)
    {
        const juce::AudioBuffer<float>& audio = states[first - 1]->audio;
        bytes += static_cast<size_t> (audio.getNumChannels()) * static_cast<size_t> (audio.getNumSamples()) * sizeof (float);
        if (bytes > kHistoryBytes && first + 1 < states.size())
            break;

        --first;
    }
    states.erase (states.begin(), states.begin() + static_cast<std::ptrdiff_t> (first));
    current -= first;
}

void SoundDocument::cut (State& state, SampleRange range, double rate)
{
    const juce::AudioBuffer<float>& audio = state.audio;
    const SampleRange part = limit (range, audio);
    if (part.isEmpty())
        return;

    const int length = audio.getNumSamples();
    const bool isInside = part.getStart() > 0 && part.getEnd() < length;
    const int blend = isInside ? juce::jmin (toSamples (kEdgeSeconds, rate), part.getStart(), part.getLength()) : 0;
    juce::AudioBuffer<float> result (audio.getNumChannels(), length - part.getLength());
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        result.copyFrom (channel, 0, audio, channel, 0, part.getStart());
        result.copyFrom (channel, part.getStart(), audio, channel, part.getEnd(), length - part.getEnd());
        if (blend > 0)
        {
            result.applyGainRamp (channel, part.getStart() - blend, blend, 1.0f, 0.0f);
            const float* removed = audio.getReadPointer (channel, part.getEnd() - blend);
            result.addFromWithRamp (channel, part.getStart() - blend, removed, blend, 0.0f, 1.0f);
        }
    }
    state.audio = std::move (result);
    state.shifts.push_back ({part.getStart(), part.getLength(), 0});
}

void SoundDocument::remove (SampleRange range)
{
    const SampleRange part = limit (range, getAudio());
    if (part.isEmpty() || part.getLength() == getLength())
        return;

    std::unique_ptr<State> state = copyState();
    cut (*state, part, sampleRate);
    push (std::move (state));
}

void SoundDocument::keep (SampleRange range)
{
    const SampleRange part = limit (range, getAudio());
    if (part.isEmpty() || part.getLength() == getLength())
        return;

    std::unique_ptr<State> state = copyState();
    cut (*state, {part.getEnd(), getLength()}, sampleRate);
    cut (*state, {0, part.getStart()}, sampleRate);
    push (std::move (state));
}

void SoundDocument::insert (int position, const juce::AudioBuffer<float>& added, double addedRate)
{
    const juce::AudioBuffer<float>& audio = getAudio();
    const juce::AudioBuffer<float> converted = convertSound (added, addedRate, sampleRate, audio.getNumChannels());
    const int start = juce::jlimit (0, getLength(), position);
    const int size = converted.getNumSamples();
    if (size == 0)
        return;

    std::unique_ptr<State> state = std::make_unique<State>();
    state->shifts = states[current]->shifts;
    state->shifts.push_back ({start, 0, size});
    state->audio.setSize (audio.getNumChannels(), getLength() + size);
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        state->audio.copyFrom (channel, 0, audio, channel, 0, start);
        state->audio.copyFrom (channel, start, converted, channel, 0, size);
        state->audio.copyFrom (channel, start + size, audio, channel, start, getLength() - start);
    }
    push (std::move (state));
}

void SoundDocument::silence (SampleRange range)
{
    std::unique_ptr<State> state = copyState();
    silencePart (state->audio, range, sampleRate);
    push (std::move (state));
}

void SoundDocument::fade (SampleRange range, bool isFadeIn)
{
    std::unique_ptr<State> state = copyState();
    fadePart (state->audio, range, isFadeIn);
    push (std::move (state));
}

void SoundDocument::changeVolume (SampleRange range, float gain)
{
    const SampleRange part = limit (range, getAudio());
    std::unique_ptr<State> state = copyState();
    state->audio.applyGain (part.getStart(), part.getLength(), gain);
    push (std::move (state));
}

void SoundDocument::maximise (SampleRange range)
{
    const float peak = getPeak (getAudio(), range);
    if (peak > 0.0f)
    {
        changeVolume (range, kLoudestPeak / peak);
    }
}

void SoundDocument::reverse (SampleRange range)
{
    std::unique_ptr<State> state = copyState();
    reversePart (state->audio, range);
    push (std::move (state));
}

void SoundDocument::removeNoise (const NoiseOptions& options)
{
    std::unique_ptr<State> state = copyState();
    syntra::removeNoise (state->audio, sampleRate, options);
    push (std::move (state));
}

bool SoundDocument::trimSilence()
{
    const SampleRange audible = findAudiblePart (getAudio(), sampleRate);
    if (audible.isEmpty() || audible.getLength() == getLength())
        return false;

    keep (audible);
    return true;
}

double SoundDocument::map (double sample, bool isEnd) const
{
    double mapped = sample;
    for (const Shift& shift : states[current]->shifts)
    {
        const double end = shift.start + shift.removed;
        const bool isAfter = mapped > end || (juce::exactlyEqual (mapped, end) && (isEnd || shift.removed > 0));
        if (isAfter)
        {
            mapped += shift.added - shift.removed;
        }
        else if (mapped > shift.start)
        {
            mapped = shift.start;
        }
    }
    return mapped;
}

double SoundDocument::mapStart (double sample) const { return map (sample, false); }

double SoundDocument::mapEnd (double sample) const { return map (sample, true); }
} // namespace syntra
