#include "ui/TempoDetection.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace syntra
{
namespace
{
    constexpr double kSlowest = 60.0;
    constexpr double kFastest = 200.0;
    constexpr double kFramesPerSecond = 200.0;
    constexpr double kShortestSeconds = 1.2;
    constexpr double kLongestSeconds = 60.0;
    constexpr double kLongestLoopSeconds = 40.0;
    constexpr double kWeakestBeat = 0.12;
    constexpr double kLoopShare = 0.75;
    constexpr double kCoarseStep = 0.25;
    constexpr double kFineStep = 0.01;
    constexpr double kWholeNumberDistance = 0.12;
    constexpr double kWindowHops = 4.0;
    constexpr float kWeakestOnset = 0.4f;
    constexpr int kCoarseBeats = 4;
    constexpr int kFineBeats = 24;

    class BeatFinder
    {
    public:
        explicit BeatFinder (std::vector<float> newOnsets) : onsets (std::move (newOnsets))
        {
            const float mean = std::accumulate (onsets.begin(), onsets.end(), 0.0f) / static_cast<float> (onsets.size());
            for (float& onset : onsets)
            {
                onset -= mean;
                energy += static_cast<double> (onset * onset);
            }
        }

        double getStrength (double bpm, int numBeats)
        {
            const double period = 60.0 * kFramesPerSecond / bpm;
            const int longest = static_cast<int> (static_cast<double> (onsets.size()) * 0.6 / period);
            const int beats = juce::jlimit (1, numBeats, longest);
            double sum = 0.0;
            for (int beat = 1; beat <= beats; ++beat)
            {
                sum += getSimilarity (period * beat);
            }
            return sum / beats;
        }

        bool isSilent() const { return energy < 1.0e-6; }

    private:
        double getSimilarity (double distance)
        {
            const int whole = static_cast<int> (distance);
            const double share = distance - whole;
            return getSimilarity (whole) * (1.0 - share) + getSimilarity (whole + 1) * share;
        }

        double getSimilarity (int distance)
        {
            const std::map<int, double>::const_iterator known = similarities.find (distance);
            if (known != similarities.end())
                return known->second;

            const size_t size = onsets.size();
            const size_t shift = static_cast<size_t> (distance) % size;
            double sum = 0.0;
            for (size_t i = 0; i < size; ++i)
            {
                const size_t other = i + shift;
                sum += static_cast<double> (onsets[i] * onsets[other < size ? other : other - size]);
            }
            return similarities[distance] = sum / energy;
        }

        std::vector<float> onsets;
        std::map<int, double> similarities;
        double energy = 0.0;
    };

    std::vector<float> findOnsets (const juce::AudioBuffer<float>& audio, double sampleRate)
    {
        const double hop = sampleRate / kFramesPerSecond;
        const int numFrames = static_cast<int> (audio.getNumSamples() / hop);
        std::vector<float> levels (static_cast<size_t> (juce::jmax (0, numFrames)) * 2);
        float loudest = 0.0f;
        for (int frame = 0; frame < numFrames; ++frame)
        {
            const int start = static_cast<int> (frame * hop);
            const int end = juce::jmin (audio.getNumSamples(), static_cast<int> ((frame + kWindowHops) * hop));
            float full = 0.0f;
            float high = 0.0f;
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            {
                const float* data = audio.getReadPointer (channel);
                for (int i = juce::jmax (1, start); i < end; ++i)
                {
                    const float difference = data[i] - data[i - 1];
                    full += data[i] * data[i];
                    high += difference * difference;
                }
            }
            const size_t index = static_cast<size_t> (frame) * 2;
            levels[index] = std::sqrt (full);
            levels[index + 1] = std::sqrt (high) * 2.0f;
            loudest = juce::jmax (loudest, levels[index], levels[index + 1]);
        }

        std::vector<float> onsets (static_cast<size_t> (juce::jmax (0, numFrames)), 0.0f);
        if (loudest <= 1.0e-5f)
            return onsets;

        const auto compress = [loudest] (float level) { return std::log1p (30.0f * level / loudest); };
        for (size_t frame = 2; frame < onsets.size(); ++frame)
        {
            for (size_t band = 0; band < 2; ++band)
            {
                const float rise = compress (levels[frame * 2 + band]) - compress (levels[(frame - 2) * 2 + band]);
                onsets[frame] += juce::jmax (0.0f, rise - 0.08f);
            }
        }

        if (onsets.empty() || *std::max_element (onsets.begin(), onsets.end()) < kWeakestOnset)
            return std::vector<float> (onsets.size(), 0.0f);

        std::vector<float> smooth (onsets.size(), 0.0f);
        const int size = static_cast<int> (onsets.size());
        for (int frame = 0; frame < size; ++frame)
        {
            for (int offset = -3; offset <= 3; ++offset)
            {
                const int other = frame + offset;
                smooth[static_cast<size_t> (frame)] +=
                    juce::isPositiveAndBelow (other, size)
                        ? onsets[static_cast<size_t> (other)] * static_cast<float> (4 - std::abs (offset))
                        : 0.0f;
            }
        }
        return smooth;
    }

    double getPreference (double bpm)
    {
        const double octaves = std::log2 (bpm / 120.0);
        return std::exp (-0.5 * octaves * octaves / (0.9 * 0.9));
    }
} // namespace

double findTempoInName (const juce::String& name)
{
    const juce::String lower = name.toLowerCase();
    const int position = lower.indexOf ("bpm");
    if (position < 0)
        return 0.0;

    const double leading = lower.substring (0, position).trimCharactersAtEnd (" _-").getTrailingIntValue();
    const double trailing = lower.substring (position + 3).trimCharactersAtStart (" _-").getDoubleValue();
    const double bpm = leading > 0.0 ? leading : trailing;
    return bpm >= 40.0 && bpm <= 300.0 ? bpm : 0.0;
}

double detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate, bool isWholeSound)
{
    const double seconds = audio.getNumSamples() / sampleRate;
    if (seconds < kShortestSeconds)
        return 0.0;

    BeatFinder beats (findOnsets (audio, sampleRate));
    if (beats.isSilent())
        return 0.0;

    double best = 0.0;
    double bestScore = 0.0;
    for (double bpm = kSlowest; bpm <= kFastest; bpm += kCoarseStep)
    {
        const double score = beats.getStrength (bpm, kCoarseBeats) * getPreference (bpm);
        if (score > bestScore)
        {
            best = bpm;
            bestScore = score;
        }
    }
    if (best <= 0.0 || beats.getStrength (best, kCoarseBeats) < kWeakestBeat)
        return 0.0;

    if (isWholeSound && seconds <= kLongestLoopSeconds)
    {
        double loop = 0.0;
        double loopScore = bestScore * kLoopShare;
        for (int count = 1; count <= 128; count *= 2)
        {
            const double bpm = count * 60.0 / seconds;
            const double score = bpm >= kSlowest && bpm <= kFastest ? beats.getStrength (bpm, kCoarseBeats) * getPreference (bpm) : 0.0;
            if (score > loopScore)
            {
                loop = bpm;
                loopScore = score;
            }
        }
        if (loop > 0.0)
            return loop;
    }

    double fine = best;
    double fineScore = 0.0;
    for (double bpm = best - 2.0 * kCoarseStep; bpm <= best + 2.0 * kCoarseStep; bpm += kFineStep)
    {
        const double score = beats.getStrength (bpm, kFineBeats);
        if (score > fineScore)
        {
            fine = bpm;
            fineScore = score;
        }
    }
    const double whole = std::round (fine);
    return std::abs (fine - whole) <= kWholeNumberDistance ? whole : fine;
}

double detectTempo (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return 0.0;

    const juce::StringPairArray& info = reader->metadataValues;
    if (info[juce::WavAudioFormat::acidOneShot].getIntValue() != 0)
        return 0.0;

    const double stored = info[juce::WavAudioFormat::acidTempo].getDoubleValue();
    if (stored >= 40.0 && stored <= 300.0 && info[juce::WavAudioFormat::acidBeats].getIntValue() > 0)
        return stored;

    const double named = findTempoInName (file.getFileNameWithoutExtension());
    if (named > 0.0)
        return named;

    const juce::int64 longest = static_cast<juce::int64> (reader->sampleRate * kLongestSeconds);
    const int numSamples = static_cast<int> (juce::jmin (reader->lengthInSamples, longest));
    juce::AudioBuffer<float> audio (juce::jlimit (1, 2, static_cast<int> (reader->numChannels)), numSamples);
    if (!reader->read (&audio, 0, numSamples, 0, true, true))
        return 0.0;

    return detectTempo (audio, reader->sampleRate, reader->lengthInSamples <= longest);
}

double foldTempo (double tempo, double target)
{
    if (tempo <= 0.0 || target <= 0.0)
        return tempo;

    return tempo * std::exp2 (std::round (std::log2 (target / tempo)));
}
} // namespace syntra
