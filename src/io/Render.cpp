#include "io/Render.h"

#include "engine/Engine.h"
#include "engine/Sequence.h"
#include "io/InstrumentWarmUp.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

namespace syntra::io
{
namespace
{
    constexpr int kWaitMs = 10;
}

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

OfflineRender::OfflineRender (const Project& source, const RenderOptions& o) : project (source.getStateCopy()), options (o)
{
    result = prepare();
    finished = result.failed();
}

OfflineRender::~OfflineRender() = default;

juce::Result OfflineRender::prepare()
{
    if (options.mode == PlayMode::Pattern && options.patternId.isNotEmpty())
    {
        if (!project.findPattern (options.patternId).isValid())
            return juce::Result::fail ("Unknown pattern id: " + options.patternId);

        project.setCurrentPattern (options.patternId);
    }

    const juce::int64 ticks = renderLengthTicks (project, options);
    if (ticks <= 0 && options.tailSeconds <= 0.0)
        return juce::Result::fail ("Nothing to render");

    for (const Automation& automation : project.getAutomations())
    {
        if (automation.getTarget() != "tempo" || options.mode == PlayMode::Pattern)
            continue;

        for (const Clip& clip : project.getClips())
        {
            followsTempo = followsTempo || (clip.getKind() == "automation" && clip.getRefId() == automation.getId());
        }
    }

    maxSamples = static_cast<juce::int64> (options.sampleRate * 60 * 60);
    tailLeft = static_cast<int> (std::ceil (options.tailSeconds * options.sampleRate));
    if (!followsTempo)
    {
        const double samplesPerTick = options.sampleRate * 60.0 / (project.getBpm() * kPpq);
        const juce::int64 numMusical = static_cast<juce::int64> (std::ceil (static_cast<double> (ticks) * samplesPerTick));
        const juce::int64 numSamples = numMusical + tailLeft;
        musicalSamples = juce::jmax ((juce::int64) 0, numMusical - 1);
        if (numSamples <= 0)
            return juce::Result::fail ("Nothing to render");
        if (numSamples > maxSamples)
            return juce::Result::fail ("Render longer than one hour");

        audio.setSize (2, static_cast<int> (numSamples));
        audio.clear();
    }

    const EngineOptions engineOptions{false, options.sampleRate, Engine::kInternalBlockSize, true};
    engine = std::make_unique<Engine> (project.getState(), project.getUndoManager(), engineOptions);
    engine->setPlayMode (options.mode);
    startTick = juce::jmax ((juce::int64) 0, options.startTick);
    endTick = startTick + ticks;
    if (options.mode == PlayMode::Song && startTick > 0)
    {
        engine->setPositionTicks (startTick);
    }
    lastTick = startTick;
    const juce::String patternId = options.mode == PlayMode::Pattern ? project.getCurrentPattern().getId() : juce::String();
    warmUp = std::make_unique<InstrumentWarmUp> (project, *engine, options.sampleRate, patternId);
    return juce::Result::ok();
}

void OfflineRender::start()
{
    warmUp = nullptr;
    engine->play();
    lastTick = engine->getTransportState().tick;
}

bool OfflineRender::isWaiting() const { return warmUp != nullptr && warmUp->isWaiting(); }

double OfflineRender::getProgress() const
{
    if (finished)
        return 1.0;
    if (!followsTempo)
        return static_cast<double> (position) / juce::jmax (1, audio.getNumSamples());

    return juce::jlimit (
        0.0, 1.0, static_cast<double> (lastTick - startTick) / static_cast<double> (juce::jmax ((juce::int64) 1, endTick - startTick)));
}

void OfflineRender::advance()
{
    if (finished)
        return;

    if (warmUp != nullptr && !warmUp->isFinished())
    {
        warmUp->advance();
        return;
    }
    if (warmUp != nullptr)
    {
        start();
    }

    if (followsTempo)
    {
        advanceWithTempo();
    }
    else
    {
        advanceFixed();
    }
}

void OfflineRender::advanceFixed()
{
    if (!stopped && position >= musicalSamples)
    {
        engine->stop();
        stopped = true;
    }

    const juce::int64 limit = stopped ? audio.getNumSamples() : musicalSamples;
    const int numSamples = static_cast<int> (juce::jmin ((juce::int64) kBlockSize, limit - position));
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, numSamples);
    engine->renderOffline (view);
    for (int channel = 0; channel < 2; ++channel)
    {
        audio.copyFrom (channel, static_cast<int> (position), view, channel, 0, numSamples);
    }
    position += numSamples;
    finished = position >= audio.getNumSamples();
}

void OfflineRender::appendBlock (int numSamples)
{
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, numSamples);
    engine->renderOffline (view);
    left.insert (left.end(), view.getReadPointer (0), view.getReadPointer (0) + numSamples);
    right.insert (right.end(), view.getReadPointer (1), view.getReadPointer (1) + numSamples);
}

int OfflineRender::getSamplesBeforeEnd() const
{
    const double ticksPerSample = engine->getTransportState().bpm / 60.0 * kPpq / options.sampleRate;
    const double samplesLeft = static_cast<double> (endTick - lastTick - 1) / ticksPerSample;
    return static_cast<int> (juce::jlimit (0.0, static_cast<double> (kBlockSize), samplesLeft / 2.0));
}

void OfflineRender::advanceWithTempo()
{
    if (!stopped)
    {
        const int numSamples = getSamplesBeforeEnd();
        if (numSamples > 0)
        {
            appendBlock (numSamples);
            lastTick = engine->getTransportState().tick;
            if (static_cast<juce::int64> (left.size()) > maxSamples)
            {
                fail ("Render longer than one hour");
            }
            return;
        }

        engine->stop();
        stopped = true;
        lastTick = endTick;
    }
    else
    {
        const int numSamples = juce::jmin (kBlockSize, tailLeft);
        appendBlock (numSamples);
        tailLeft -= numSamples;
    }

    if (tailLeft <= 0)
    {
        finishWithTempo();
    }
}

void OfflineRender::finishWithTempo()
{
    const int numSamples = static_cast<int> (left.size());
    audio.setSize (2, numSamples);
    audio.copyFrom (0, 0, left.data(), numSamples);
    audio.copyFrom (1, 0, right.data(), numSamples);
    finished = true;
}

void OfflineRender::fail (const juce::String& message)
{
    result = juce::Result::fail (message);
    finished = true;
}

juce::Result renderToBuffer (const Project& source, const RenderOptions& options, juce::AudioBuffer<float>& out)
{
    OfflineRender render (source, options);
    while (!render.isFinished())
    {
        render.advance();
        if (render.isWaiting())
        {
            juce::Thread::sleep (kWaitMs);
        }
    }
    if (render.getResult().wasOk())
    {
        out = std::move (render.getAudio());
    }
    return render.getResult();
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
