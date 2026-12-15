#pragma once
// Built-in effects (Session A, M3). All are syntra::BuiltinProcessor effects: stereo in/out, real-time safe,
// parameter IDs permanent. Registered by registerFxBuiltins() (called from registerCoreBuiltins()).

#include "engine/BuiltinProcessor.h"

#include <juce_dsp/juce_dsp.h>

#include <complex>

namespace syntra::fx
{
void registerFxBuiltins();

/** Base for built-in effects: parameter access helpers. */
class FxBase : public BuiltinProcessor
{
public:
    FxBase (const juce::String& id, juce::AudioProcessorValueTreeState::ParameterLayout layout,
            const BusesProperties& buses = defaultBuses (ProcessorKind::Effect));

    void releaseResources() override {}
    using BuiltinProcessor::processBlock;

protected:
    /** Main stereo in/out plus a stereo sidechain input (channels 2-3), for compressor and gate. */
    static BusesProperties sidechainBuses();
    static bool sidechainLayoutOk (const BusesLayout&);

    /** Look parameters up once in the constructor; never by name on the audio thread (String allocates). */
    std::atomic<float>* param (const char* id) const
    {
        auto* p = apvts.getRawParameterValue (id);
        jassert (p != nullptr);
        return p;
    }
    double sampleRate = 48000.0;
};

// ---- layout helpers -------------------------------------------------------------------------------
using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
std::unique_ptr<juce::AudioParameterFloat> floatParam (const char* id, const char* name, float min, float max, float def,
                                                       const char* label = "", float skewCentre = 0.0f);
std::unique_ptr<juce::AudioParameterChoice> choiceParam (const char* id, const char* name, juce::StringArray choices, int def);
std::unique_ptr<juce::AudioParameterBool> boolParam (const char* id, const char* name, bool def);

/** RBJ biquad, transposed direct form II, coefficients computed without allocation. */
struct Biquad
{
    enum class Type
    {
        Peak,
        LowShelf,
        HighShelf,
        LowCut,
        HighCut,
        BandPass
    };

    void set (Type, double sampleRate, double freq, double q, double gainDb) noexcept;
    float process (float x, int channel) noexcept
    {
        auto& z = state[(size_t) channel];
        const double y = b0 * x + z[0];
        z[0] = b1 * x - a1 * y + z[1];
        z[1] = b2 * x - a2 * y;
        return (float) y;
    }
    void reset() noexcept { state = {}; }
    /** Magnitude response in dB at `freq` (for UI curves). */
    double magnitudeDb (double freq, double sampleRate) const noexcept;

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<std::array<double, 2>, 2> state{};
};
} // namespace syntra::fx

namespace syntra::fx
{
// ---- EQ & filter ----------------------------------------------------------------------------------
class ParametricEq final : public FxBase
{
public:
    static constexpr int kNumBands = 8;
    static inline const juce::String kTypeId{"eq"};
    ParametricEq();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    /** Combined response in dB at `freq` (for the UI curve; approximate while parameters change). */
    double responseDb (double freq) const noexcept;

private:
    void updateBands() noexcept;
    struct Band
    {
        std::atomic<float>*type, *freq, *gain, *q;
        float lastType = -1, lastFreq = -1, lastGain = -100, lastQ = -1;
        Biquad filter;
        bool active = false;
    };
    std::array<Band, kNumBands> bands;
    std::atomic<float>* output;
};

class FilterFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"filter"};
    FilterFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;

private:
    juce::dsp::StateVariableTPTFilter<float> svf;
    std::atomic<float>*mode, *cutoff, *resonance, *drive;
};

// ---- dynamics -------------------------------------------------------------------------------------
/** Feed-forward compressor with soft knee, makeup gain and an optional sidechain input (second bus). */
class CompressorFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"compressor"};
    CompressorFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    float getGainReductionDb() const noexcept { return gainReductionDb.load(); }

private:
    std::atomic<float>*threshold, *ratio, *attack, *release, *knee, *makeup, *useSidechain;
    float envelopeDb = -120.0f;
    std::atomic<float> gainReductionDb{0.0f};
};

class LimiterFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"limiter"};
    LimiterFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    float getGainReductionDb() const noexcept { return gainReductionDb.load(); }

private:
    std::atomic<float>*ceiling, *gain, *release;
    float envelope = 1.0f;
    std::atomic<float> gainReductionDb{0.0f};
};

class GateFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"gate"};
    GateFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

private:
    std::atomic<float>*threshold, *range, *attack, *hold, *release, *useSidechain;
    float gateGain = 0.0f, envelope = 0.0f;
    int holdCounter = 0;
};

// ---- time-based -----------------------------------------------------------------------------------
class DelayFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"delay"};
    DelayFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    double getTailLengthSeconds() const override { return 10.0; }

private:
    std::atomic<float>*sync, *division, *timeMs, *feedback, *wet, *dry, *pingPong, *lowCut, *highCut;
    juce::AudioBuffer<float> line; // allocated in prepareToPlay (max 4 s)
    int writePos = 0;
    float smoothedDelay = -1.0f;
    Biquad tone;
    float lowCutState[2]{};
};

class ReverbFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"reverb"};
    ReverbFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;
    double getTailLengthSeconds() const override { return 8.0; }

private:
    juce::Reverb reverb;
    std::atomic<float>*size, *damping, *width, *wet, *dry, *freeze, *preDelayMs;
    juce::AudioBuffer<float> preDelay; // allocated in prepareToPlay (max 250 ms)
    int preDelayPos = 0;
};

// ---- colour & modulation ------------------------------------------------------------------------
class DistortionFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"distortion"};
    DistortionFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;

private:
    std::atomic<float>*mode, *drive, *tone, *output;
    Biquad toneFilter;
    float lastTone = -1.0f;
};

/** Chorus and flanger share one modulated-delay engine (flanger = short delay with feedback). */
class ModDelayFx final : public FxBase
{
public:
    ModDelayFx (const juce::String& id, bool isFlanger);
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;

private:
    bool flanger;
    std::atomic<float>*rate, *depth, *delayMs, *feedback, *mix;
    juce::AudioBuffer<float> line; // 50 ms
    int writePos = 0;
    double phase = 0.0;
    float fbState[2]{};
};

class PhaserFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"phaser"};
    PhaserFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;

private:
    std::atomic<float>*rate, *depth, *centre, *feedback, *mix;
    static constexpr int kStages = 6;
    float stageState[2][kStages]{};
    float fb[2]{};
    double phase = 0.0;
};

class BitcrusherFx final : public FxBase
{
public:
    static inline const juce::String kTypeId{"bitcrusher"};
    BitcrusherFx();
    void prepareToPlay (double, int) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) SYNTRA_NONBLOCKING override;

private:
    std::atomic<float>*bits, *downsample, *mix;
    float held[2]{};
    double counter = 0.0;
};
} // namespace syntra::fx
