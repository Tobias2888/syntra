#pragma once
// Offline rendering (Session A): used by syntra-cli render, the MCP `render` tool and (later) export.

#include "engine/EngineFacade.h"
#include "model/Model.h"

namespace syntra
{
class Engine;
}

namespace syntra::io
{
class InstrumentWarmUp;
}

namespace syntra::io
{
struct RenderOptions
{
    PlayMode mode = PlayMode::Song;
    juce::String patternId;    // pattern mode: which pattern (empty = current pattern)
    int patternLoops = 1;      // pattern mode: how many times to play the pattern
    juce::int64 startTick = 0; // song mode range; endTick < 0 = end of the song
    juce::int64 endTick = -1;
    double tailSeconds = 2.0; // extra time for releases and reverb tails
    double sampleRate = 48000.0;
    int bitsPerSample = 24; // WAV: 16, 24 or 32 (float)
};

struct AudioStats
{
    double durationSeconds = 0.0;
    float peak = 0.0f;      // linear, max over channels
    float rms = 0.0f;       // linear, over all channels
    double lufs = -100.0;   // integrated loudness (ITU-R BS.1770-4); -100 = silence
    int clippedSamples = 0; // samples with |x| >= 1
    bool silent = true;

    float peakDb() const { return juce::Decibels::gainToDecibels (peak, -100.0f); }
    float rmsDb() const { return juce::Decibels::gainToDecibels (rms, -100.0f); }
    juce::var toVar() const;
};

class OfflineRender final
{
public:
    OfflineRender (const Project& source, const RenderOptions& options);
    ~OfflineRender();

    const juce::Result& getResult() const noexcept { return result; }
    bool isFinished() const noexcept { return finished; }
    bool isWaiting() const;
    double getProgress() const;
    void advance();
    juce::AudioBuffer<float>& getAudio() noexcept { return audio; }

private:
    juce::Result prepare();
    void start();
    void advanceFixed();
    void advanceWithTempo();
    void appendBlock (int numSamples);
    int getSamplesBeforeEnd() const;
    void finishWithTempo();
    void fail (const juce::String& message);

    static constexpr int kBlockSize = 512;

    Project project;
    RenderOptions options;
    juce::AudioBuffer<float> audio;
    juce::AudioBuffer<float> scratch{2, kBlockSize};
    std::unique_ptr<Engine> engine;
    std::unique_ptr<InstrumentWarmUp> warmUp;
    juce::int64 startTick = 0;
    juce::int64 endTick = 0;
    juce::int64 lastTick = 0;
    juce::int64 maxSamples = 0;
    juce::int64 musicalSamples = 0;
    juce::int64 position = 0;
    int tailLeft = 0;
    bool followsTempo = false;
    bool stopped = false;
    bool finished = false;
    std::vector<float> left;
    std::vector<float> right;
    juce::Result result = juce::Result::ok();
};

/** Renders the project into `out` (resized to stereo and the right length). The project is
    copied; it is not modified. Processor states are taken from the model, so call
    storeProcessorStates() first when rendering a project that is open in a live engine. */
juce::Result renderToBuffer (const Project&, const RenderOptions&, juce::AudioBuffer<float>& out);

/** Renders to a WAV file and optionally returns statistics. */
juce::Result renderToWavFile (const Project&, const RenderOptions&, const juce::File& wav, AudioStats* stats = nullptr);

AudioStats analyse (const juce::AudioBuffer<float>&, double sampleRate);

/** Average level per octave band (centres 31.5 Hz .. 16 kHz) in dBFS of the mono sum, from an FFT. */
std::vector<std::pair<double, double>> octaveSpectrum (const juce::AudioBuffer<float>&, double sampleRate);

/** Reads an audio file (WAV, AIFF, FLAC, OGG, MP3) into a stereo buffer; at most `maxSeconds`. */
juce::Result readAudioFile (const juce::File&, juce::AudioBuffer<float>& out, double& sampleRate, double maxSeconds = 600.0);

/** Integrated loudness in LUFS (ITU-R BS.1770-4, gated). Returns -100 for silence. */
double integratedLoudness (const juce::AudioBuffer<float>&, double sampleRate);

/** Ticks covered by a render with these options (without tail). */
juce::int64 renderLengthTicks (const Project&, const RenderOptions&);
} // namespace syntra::io
