#include "io/Render.h"

#include "engine/Engine.h"
#include "engine/Sequence.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

namespace syntra::io
{
juce::var AudioStats::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("durationSeconds", durationSeconds);
    o->setProperty ("peakDb", juce::roundToInt (peakDb() * 10.0f) / 10.0);
    o->setProperty ("rmsDb", juce::roundToInt (rmsDb() * 10.0f) / 10.0);
    o->setProperty ("lufs", juce::roundToInt (lufs * 10.0) / 10.0);
    o->setProperty ("clippedSamples", clippedSamples);
    o->setProperty ("silent", silent);
    return juce::var (o);
}

juce::int64 renderLengthTicks (const Project& project, const RenderOptions& options)
{
    if (options.mode == PlayMode::Pattern)
    {
        auto pattern = options.patternId.isNotEmpty() ? project.findPattern (options.patternId) : project.getCurrentPattern();
        return pattern.isValid() ? pattern.getLengthTicks() * juce::jmax (1, options.patternLoops) : 0;
    }

    const auto songEnd = compileSong (project, {}, 0.0f).length;
    const auto end = options.endTick >= 0 ? juce::jmin (options.endTick, songEnd) : songEnd;
    return juce::jmax ((juce::int64) 0, end - juce::jmax ((juce::int64) 0, options.startTick));
}

juce::Result renderToBuffer (const Project& source, const RenderOptions& options, juce::AudioBuffer<float>& out)
{
    Project project (source.getStateCopy());
    if (options.mode == PlayMode::Pattern && options.patternId.isNotEmpty())
    {
        if (!project.findPattern (options.patternId).isValid())
            return juce::Result::fail ("Unknown pattern id: " + options.patternId);
        project.setCurrentPattern (options.patternId);
    }

    const auto ticks = renderLengthTicks (project, options);
    if (ticks <= 0 && options.tailSeconds <= 0.0)
        return juce::Result::fail ("Nothing to render");

    Engine engine (project.getState(), project.getUndoManager(), {false, options.sampleRate, Engine::kInternalBlockSize});
    engine.setPlayMode (options.mode);
    if (options.mode == PlayMode::Song && options.startTick > 0)
        engine.setPositionTicks (options.startTick);
    engine.play();

    const auto maxSamples = (juce::int64) (options.sampleRate * 60 * 60);
    const int tailSamples = (int) std::ceil (options.tailSeconds * options.sampleRate);
    constexpr int block = 512;
    juce::AudioBuffer<float> scratch (2, block);

    // Tempo automation makes the length depend on the tempo curve: then follow the transport until it reaches
    // the end; otherwise compute the exact length from the constant tempo.
    bool tempoAutomated = false;
    for (auto& a : project.getAutomations())
        if (a.getTarget() == "tempo")
            for (auto& c : project.getClips())
                tempoAutomated |= c.getKind() == "automation" && c.getRefId() == a.getId();

    if (!tempoAutomated || options.mode == PlayMode::Pattern)
    {
        const double samplesPerTick = options.sampleRate * 60.0 / (project.getBpm() * kPpq);
        const auto musical = (juce::int64) std::ceil ((double) ticks * samplesPerTick);
        const auto numSamples = musical + tailSamples;
        if (numSamples <= 0)
            return juce::Result::fail ("Nothing to render");
        if (numSamples > maxSamples)
            return juce::Result::fail ("Render longer than one hour");

        out.setSize (2, (int) numSamples);
        out.clear();
        bool stopped = false;
        for (juce::int64 pos = 0; pos < numSamples;)
        {
            // stop exactly at the end of the musical part so the tail does not loop back to the start
            if (!stopped && pos >= musical)
            {
                engine.stop();
                stopped = true;
            }
            const auto limit = stopped ? numSamples : musical;
            const int n = (int) juce::jmin ((juce::int64) block, limit - pos);
            juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, n);
            engine.renderOffline (view);
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom (ch, (int) pos, view, ch, 0, n);
            pos += n;
        }
        return juce::Result::ok();
    }

    const auto endTick = juce::jmax ((juce::int64) 0, options.startTick) + ticks;
    std::vector<float> left, right;
    auto append = [&] (int n)
    {
        juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, n);
        engine.renderOffline (view);
        left.insert (left.end(), view.getReadPointer (0), view.getReadPointer (0) + n);
        right.insert (right.end(), view.getReadPointer (1), view.getReadPointer (1) + n);
    };

    auto last = engine.getTransportState().tick;
    for (;;)
    {
        append (block);
        const auto now = engine.getTransportState().tick;
        if (now >= endTick || now < last) // reached the end (or wrapped to the loop start)
            break;
        last = now;
        if ((juce::int64) left.size() > maxSamples)
            return juce::Result::fail ("Render longer than one hour");
    }
    engine.stop();
    for (int done = 0; done < tailSamples; done += block)
        append (juce::jmin (block, tailSamples - done));

    out.setSize (2, (int) left.size());
    out.copyFrom (0, 0, left.data(), (int) left.size());
    out.copyFrom (1, 0, right.data(), (int) right.size());
    return juce::Result::ok();
}

juce::Result renderToWavFile (const Project& project, const RenderOptions& options, const juce::File& wav, AudioStats* stats)
{
    juce::AudioBuffer<float> buffer;
    auto result = renderToBuffer (project, options, buffer);
    if (result.failed())
        return result;

    if (!wav.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create " + wav.getParentDirectory().getFullPathName());
    wav.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
    if (!static_cast<juce::FileOutputStream&> (*stream).openedOk())
        return juce::Result::fail ("Could not write " + wav.getFullPathName());

    juce::WavAudioFormat format;
    const int bits = options.bitsPerSample == 16 || options.bitsPerSample == 32 ? options.bitsPerSample : 24;
    auto writer =
        format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                            .withSampleRate (options.sampleRate)
                                            .withNumChannels (2)
                                            .withBitsPerSample (bits)
                                            .withSampleFormat (bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                                          : juce::AudioFormatWriterOptions::SampleFormat::integral));
    if (writer == nullptr)
        return juce::Result::fail ("Could not create a WAV writer");
    if (!writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
        return juce::Result::fail ("Writing the WAV file failed");
    writer.reset();

    if (stats != nullptr)
        *stats = analyse (buffer, options.sampleRate);
    return juce::Result::ok();
}

// ---- analysis ------------------------------------------------------------------------------------
namespace
{
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;

        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    // K-weighting filters from ITU-R BS.1770-4 for any sample rate (libebur128's design; reproduces the
    // ITU 48 kHz coefficients exactly).
    std::pair<Biquad, Biquad> kWeighting (double fs)
    {
        Biquad shelf, hp;
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / fs);
            const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
            shelf.b1 = 2.0 * (K * K - Vh) / a0;
            shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
            shelf.a1 = 2.0 * (K * K - 1.0) / a0;
            shelf.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / fs);
            const double a0 = 1.0 + K / Q + K * K;
            hp.b0 = 1.0;
            hp.b1 = -2.0;
            hp.b2 = 1.0;
            hp.a1 = 2.0 * (K * K - 1.0) / a0;
            hp.a2 = (1.0 - K / Q + K * K) / a0;
        }
        return {shelf, hp};
    }
} // namespace

double integratedLoudness (const juce::AudioBuffer<float>& buffer, double fs)
{
    const int numSamples = buffer.getNumSamples();
    const int blockLen = (int) std::round (0.4 * fs);
    const int hop = (int) std::round (0.1 * fs);
    if (numSamples < blockLen || buffer.getNumChannels() == 0)
        return -100.0;

    // K-weighted squared signal summed over channels (L/R weight 1.0)
    std::vector<double> power ((size_t) numSamples, 0.0);
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        auto [shelf, hp] = kWeighting (fs);
        const float* x = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            const double y = hp.process (shelf.process (x[i]));
            power[(size_t) i] += y * y;
        }
    }

    // prefix sums for fast block means
    std::vector<double> prefix ((size_t) numSamples + 1, 0.0);
    for (int i = 0; i < numSamples; ++i)
        prefix[(size_t) i + 1] = prefix[(size_t) i] + power[(size_t) i];

    std::vector<double> blocks;
    for (int start = 0; start + blockLen <= numSamples; start += hop)
        blocks.push_back ((prefix[(size_t) (start + blockLen)] - prefix[(size_t) start]) / blockLen);

    auto loudness = [] (double z) { return -0.691 + 10.0 * std::log10 (z); };

    double sum = 0.0;
    int count = 0;
    for (double z : blocks)
        if (z > 0.0 && loudness (z) > -70.0)
        {
            sum += z;
            ++count;
        }
    if (count == 0)
        return -100.0;

    const double relativeGate = loudness (sum / count) - 10.0;
    sum = 0.0;
    count = 0;
    for (double z : blocks)
        if (z > 0.0 && loudness (z) > -70.0 && loudness (z) > relativeGate)
        {
            sum += z;
            ++count;
        }
    return count > 0 ? loudness (sum / count) : -100.0;
}

AudioStats analyse (const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    AudioStats s;
    s.durationSeconds = buffer.getNumSamples() / sampleRate;
    double sumSquares = 0.0;
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const float* x = buffer.getReadPointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float a = std::abs (x[i]);
            s.peak = juce::jmax (s.peak, a);
            sumSquares += (double) a * a;
            if (a >= 1.0f)
                ++s.clippedSamples;
        }
    }
    const auto total = (double) buffer.getNumSamples() * juce::jmax (1, buffer.getNumChannels());
    s.rms = (float) std::sqrt (sumSquares / total);
    s.silent = s.peak < 1.0e-5f;
    s.lufs = integratedLoudness (buffer, sampleRate);
    return s;
}
std::vector<std::pair<double, double>> octaveSpectrum (const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    constexpr int order = 13, size = 1 << order;
    static const double centres[] = {31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    std::vector<double> power (std::size (centres), 0.0);

    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window (size, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> frame ((size_t) size * 2);
    int frames = 0;
    const int channels = juce::jmin (2, buffer.getNumChannels());

    for (int start = 0; start + size <= buffer.getNumSamples(); start += size / 2)
    {
        std::fill (frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                v += buffer.getSample (ch, start + i);
            frame[(size_t) i] = v / (float) juce::jmax (1, channels);
        }
        window.multiplyWithWindowingTable (frame.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform (frame.data());
        for (int bin = 1; bin < size / 2; ++bin)
        {
            const double f = bin * sampleRate / size;
            for (size_t b = 0; b < std::size (centres); ++b)
                if (f >= centres[b] / std::sqrt (2.0) && f < centres[b] * std::sqrt (2.0))
                {
                    const double mag = frame[(size_t) bin] / (size / 4.0); // Hann window: amplitude scale ~ N/4
                    power[b] += mag * mag;
                }
        }
        ++frames;
    }

    std::vector<std::pair<double, double>> result;
    for (size_t b = 0; b < std::size (centres); ++b)
        result.push_back ({centres[b], frames > 0 && power[b] > 0.0 ? 10.0 * std::log10 (power[b] / frames) : -120.0});
    return result;
}

juce::Result readAudioFile (const juce::File& file, juce::AudioBuffer<float>& out, double& sampleRate, double maxSeconds)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return juce::Result::fail ("Cannot read audio file " + file.getFileName());
    sampleRate = reader->sampleRate;
    const auto n = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * maxSeconds));
    out.setSize (2, juce::jmax (1, n));
    reader->read (&out, 0, n, 0, true, true);
    if (reader->numChannels == 1)
        out.copyFrom (1, 0, out, 0, 0, n);
    return juce::Result::ok();
}
} // namespace syntra::io
