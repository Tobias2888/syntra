#include "instruments/DrumSynth.h"

namespace syntra
{
namespace
{
    constexpr float kMemberBendRange = 48.0f;
    constexpr float kKeyboardBendRange = 2.0f;
    constexpr float kSilence = 0.0001f;
    constexpr float kDecayDepth = 6.9f;
    constexpr float kOvertoneRatio = 1.593f;
    constexpr float kFadeMs = 3.0f;
    constexpr float kClickMs = 6.0f;
    constexpr float kOutputGain = 0.7f;
    constexpr int kCentreKey = 60;
    constexpr std::array<float, 6> kMetalRatios{1.0f, 1.483f, 1.8f, 2.546f, 2.63f, 3.897f};

    enum ParameterIndex : size_t
    {
        bodyLevel,
        bodyPitch,
        bodyDecay,
        bodyOvertone,
        sweepAmount,
        sweepTime,
        clickLevel,
        noiseLevel,
        noiseFilter,
        noiseTone,
        noiseResonance,
        noiseDecay,
        noiseWidth,
        noiseBursts,
        burstSpacing,
        metalLevel,
        metalPitch,
        metalTone,
        metalDecay,
        metalRing,
        drive,
        keyTracking,
        overlap,
        velocityAmount,
        outputGain,
        finePitch,
        lengthScale
    };

    constexpr const char* kFilters = "Low pass|Band pass|High pass";
    constexpr const char* kOverlap = "Cut itself|Ring on";

    constexpr std::array<InstrumentParameter, DrumSynth::kNumParameters> kParameters{
        {{"body_level", "Body level", 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, "", nullptr},
         {"body_pitch", "Body pitch", 20.0f, 2000.0f, 0.0f, 200.0f, 48.0f, "Hz", nullptr},
         {"body_decay", "Body decay", 10.0f, 4000.0f, 0.0f, 400.0f, 800.0f, "ms", nullptr},
         {"body_overtone", "Overtone", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"sweep_amount", "Pitch drop", 0.0f, 60.0f, 0.0f, 0.0f, 30.0f, "st", nullptr},
         {"sweep_time", "Drop time", 5.0f, 1000.0f, 0.0f, 100.0f, 60.0f, "ms", nullptr},
         {"click_level", "Click", 0.0f, 1.0f, 0.0f, 0.0f, 0.15f, "", nullptr},
         {"noise_level", "Noise level", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"noise_filter", "Noise filter", 0.0f, 2.0f, 1.0f, 0.0f, 1.0f, "", kFilters},
         {"noise_tone", "Noise tone", 100.0f, 16000.0f, 0.0f, 2000.0f, 3000.0f, "Hz", nullptr},
         {"noise_resonance", "Noise resonance", 0.0f, 1.0f, 0.0f, 0.0f, 0.2f, "", nullptr},
         {"noise_decay", "Noise decay", 5.0f, 4000.0f, 0.0f, 250.0f, 180.0f, "ms", nullptr},
         {"noise_width", "Noise width", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"noise_bursts", "Claps", 1.0f, 6.0f, 1.0f, 0.0f, 1.0f, "", nullptr},
         {"burst_spacing", "Clap spacing", 3.0f, 60.0f, 0.0f, 0.0f, 11.0f, "ms", nullptr},
         {"metal_level", "Metal level", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"metal_pitch", "Metal pitch", 80.0f, 2000.0f, 0.0f, 400.0f, 330.0f, "Hz", nullptr},
         {"metal_tone", "Metal tone", 300.0f, 14000.0f, 0.0f, 4000.0f, 7000.0f, "Hz", nullptr},
         {"metal_decay", "Metal decay", 10.0f, 6000.0f, 0.0f, 400.0f, 90.0f, "ms", nullptr},
         {"metal_ring", "Metal resonance", 0.0f, 1.0f, 0.0f, 0.0f, 0.1f, "", nullptr},
         {"drive", "Drive", 0.0f, 1.0f, 0.0f, 0.0f, 0.1f, "", nullptr},
         {"key_tracking", "Key tracking", 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, "", nullptr},
         {"overlap", "New hits", 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, "", kOverlap},
         {"velocity", "Velocity to volume", 0.0f, 1.0f, 0.0f, 0.0f, 0.8f, "", nullptr},
         {"gain", "Gain", 0.0f, 2.0f, 0.0f, 0.0f, 1.0f, "", nullptr},
         {"pitch", "Pitch", -24.0f, 24.0f, 0.0f, 0.0f, 0.0f, "st", nullptr},
         {"length", "Length", 0.25f, 4.0f, 0.0f, 1.0f, 1.0f, "x", nullptr}}};

    const std::vector<InstrumentPreset>& getPresets()
    {
        static const std::vector<InstrumentPreset> presets{{"Kick: Deep", {}},
                                                           {"Kick: Punchy",
                                                            {{"body_pitch", 55.0f},
                                                             {"body_decay", 480.0f},
                                                             {"sweep_amount", 36.0f},
                                                             {"sweep_time", 55.0f},
                                                             {"click_level", 0.4f},
                                                             {"drive", 0.3f}}},
                                                           {"Kick: Long 808",
                                                            {{"body_pitch", 44.0f},
                                                             {"body_decay", 1800.0f},
                                                             {"sweep_amount", 18.0f},
                                                             {"sweep_time", 60.0f},
                                                             {"click_level", 0.1f},
                                                             {"drive", 0.35f}}},
                                                           {"Kick: Hard",
                                                            {{"body_pitch", 52.0f},
                                                             {"body_decay", 650.0f},
                                                             {"sweep_amount", 48.0f},
                                                             {"sweep_time", 110.0f},
                                                             {"click_level", 0.5f},
                                                             {"drive", 0.85f},
                                                             {"gain", 1.0f}}},
                                                           {"Kick: Soft",
                                                            {{"body_pitch", 58.0f},
                                                             {"body_decay", 420.0f},
                                                             {"sweep_amount", 12.0f},
                                                             {"sweep_time", 40.0f},
                                                             {"click_level", 0.0f},
                                                             {"drive", 0.0f}}},
                                                           {"Snare: Classic",
                                                            {{"body_level", 0.55f},
                                                             {"body_pitch", 185.0f},
                                                             {"body_decay", 240.0f},
                                                             {"body_overtone", 0.5f},
                                                             {"sweep_amount", 8.0f},
                                                             {"sweep_time", 25.0f},
                                                             {"noise_level", 0.75f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 700.0f},
                                                             {"noise_decay", 380.0f},
                                                             {"noise_width", 0.3f}}},
                                                           {"Snare: Fat",
                                                            {{"body_level", 0.8f},
                                                             {"body_pitch", 150.0f},
                                                             {"body_decay", 320.0f},
                                                             {"body_overtone", 0.35f},
                                                             {"sweep_amount", 14.0f},
                                                             {"sweep_time", 35.0f},
                                                             {"noise_level", 0.8f},
                                                             {"noise_filter", 1.0f},
                                                             {"noise_tone", 2600.0f},
                                                             {"noise_resonance", 0.0f},
                                                             {"noise_decay", 480.0f},
                                                             {"noise_width", 0.4f},
                                                             {"drive", 0.35f}}},
                                                           {"Snare: Tight",
                                                            {{"body_level", 0.5f},
                                                             {"body_pitch", 220.0f},
                                                             {"body_decay", 80.0f},
                                                             {"body_overtone", 0.5f},
                                                             {"sweep_amount", 10.0f},
                                                             {"sweep_time", 15.0f},
                                                             {"click_level", 0.4f},
                                                             {"noise_level", 0.7f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 1300.0f},
                                                             {"noise_decay", 180.0f}}},
                                                           {"Snare: Rim",
                                                            {{"body_level", 0.7f},
                                                             {"body_pitch", 820.0f},
                                                             {"body_decay", 35.0f},
                                                             {"body_overtone", 0.9f},
                                                             {"sweep_amount", 4.0f},
                                                             {"sweep_time", 10.0f},
                                                             {"click_level", 0.7f},
                                                             {"noise_level", 0.15f},
                                                             {"noise_decay", 25.0f}}},
                                                           {"Clap: Classic",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"noise_level", 1.0f},
                                                             {"noise_filter", 1.0f},
                                                             {"noise_tone", 1250.0f},
                                                             {"noise_resonance", 0.35f},
                                                             {"noise_decay", 340.0f},
                                                             {"noise_width", 0.35f},
                                                             {"noise_bursts", 4.0f},
                                                             {"burst_spacing", 11.0f},
                                                             {"gain", 2.0f}}},
                                                           {"Clap: Wide",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"noise_level", 1.0f},
                                                             {"noise_filter", 1.0f},
                                                             {"noise_tone", 1700.0f},
                                                             {"noise_resonance", 0.2f},
                                                             {"noise_decay", 600.0f},
                                                             {"noise_width", 1.0f},
                                                             {"noise_bursts", 5.0f},
                                                             {"burst_spacing", 14.0f},
                                                             {"gain", 1.7f}}},
                                                           {"Clap: Finger snap",
                                                            {{"body_level", 0.25f},
                                                             {"body_pitch", 1500.0f},
                                                             {"body_decay", 30.0f},
                                                             {"sweep_amount", 3.0f},
                                                             {"click_level", 0.0f},
                                                             {"noise_level", 0.9f},
                                                             {"noise_filter", 1.0f},
                                                             {"noise_tone", 2600.0f},
                                                             {"noise_resonance", 0.6f},
                                                             {"noise_decay", 150.0f},
                                                             {"noise_bursts", 2.0f},
                                                             {"burst_spacing", 9.0f},
                                                             {"gain", 2.0f}}},
                                                           {"Hat: Closed",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"metal_level", 0.8f},
                                                             {"metal_decay", 130.0f},
                                                             {"metal_tone", 7500.0f},
                                                             {"noise_level", 0.35f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 8000.0f},
                                                             {"noise_decay", 90.0f},
                                                             {"gain", 1.3f}}},
                                                           {"Hat: Open",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"metal_level", 0.8f},
                                                             {"metal_decay", 1000.0f},
                                                             {"metal_tone", 7000.0f},
                                                             {"noise_level", 0.35f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 7500.0f},
                                                             {"noise_decay", 700.0f},
                                                             {"noise_width", 0.4f},
                                                             {"gain", 1.3f}}},
                                                           {"Hat: Soft",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"noise_level", 0.9f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 9000.0f},
                                                             {"noise_decay", 110.0f},
                                                             {"gain", 1.2f}}},
                                                           {"Shaker",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"noise_level", 0.9f},
                                                             {"noise_filter", 1.0f},
                                                             {"noise_tone", 6500.0f},
                                                             {"noise_resonance", 0.3f},
                                                             {"noise_decay", 80.0f},
                                                             {"noise_bursts", 2.0f},
                                                             {"burst_spacing", 35.0f},
                                                             {"gain", 1.6f}}},
                                                           {"Cymbal: Crash",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.1f},
                                                             {"metal_level", 0.6f},
                                                             {"metal_pitch", 420.0f},
                                                             {"metal_decay", 2800.0f},
                                                             {"metal_tone", 4500.0f},
                                                             {"noise_level", 0.6f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 5000.0f},
                                                             {"noise_decay", 2200.0f},
                                                             {"noise_width", 1.0f},
                                                             {"overlap", 1.0f},
                                                             {"gain", 1.2f}}},
                                                           {"Cymbal: Ride",
                                                            {{"body_level", 0.12f},
                                                             {"body_pitch", 1900.0f},
                                                             {"body_decay", 500.0f},
                                                             {"body_overtone", 0.8f},
                                                             {"sweep_amount", 0.0f},
                                                             {"click_level", 0.2f},
                                                             {"metal_level", 0.5f},
                                                             {"metal_pitch", 560.0f},
                                                             {"metal_decay", 1500.0f},
                                                             {"metal_tone", 6000.0f},
                                                             {"noise_level", 0.1f},
                                                             {"noise_filter", 2.0f},
                                                             {"noise_tone", 8000.0f},
                                                             {"noise_decay", 900.0f},
                                                             {"overlap", 1.0f},
                                                             {"gain", 1.3f}}},
                                                           {"Cowbell",
                                                            {{"body_level", 0.0f},
                                                             {"click_level", 0.0f},
                                                             {"metal_level", 0.8f},
                                                             {"metal_pitch", 540.0f},
                                                             {"metal_tone", 700.0f},
                                                             {"metal_ring", 0.5f},
                                                             {"metal_decay", 500.0f},
                                                             {"drive", 0.2f},
                                                             {"gain", 1.2f}}},
                                                           {"Tom: Low",
                                                            {{"body_pitch", 85.0f},
                                                             {"body_decay", 850.0f},
                                                             {"body_overtone", 0.25f},
                                                             {"sweep_amount", 9.0f},
                                                             {"sweep_time", 120.0f},
                                                             {"noise_level", 0.08f},
                                                             {"noise_decay", 90.0f}}},
                                                           {"Tom: High",
                                                            {{"body_pitch", 165.0f},
                                                             {"body_decay", 560.0f},
                                                             {"body_overtone", 0.25f},
                                                             {"sweep_amount", 8.0f},
                                                             {"sweep_time", 80.0f},
                                                             {"noise_level", 0.08f},
                                                             {"noise_decay", 70.0f}}},
                                                           {"Conga",
                                                            {{"body_pitch", 240.0f},
                                                             {"body_decay", 400.0f},
                                                             {"body_overtone", 0.3f},
                                                             {"sweep_amount", 3.0f},
                                                             {"sweep_time", 20.0f},
                                                             {"click_level", 0.35f},
                                                             {"drive", 0.0f}}},
                                                           {"Zap",
                                                            {{"body_pitch", 70.0f},
                                                             {"body_decay", 260.0f},
                                                             {"sweep_amount", 60.0f},
                                                             {"sweep_time", 200.0f},
                                                             {"click_level", 0.0f},
                                                             {"drive", 0.4f}}}};
        return presets;
    }
} // namespace

DrumSynth::DrumSynth()
    : BuiltinProcessor (kTypeId, ProcessorKind::Instrument, defaultBuses (ProcessorKind::Instrument),
                        createInstrumentLayout (kParameters.data(), kParameters.size()))
{
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        parameters[i] = paramRef (kParameters[i].id);
    }
    for (size_t i = 0; i < sine.size(); ++i)
    {
        sine[i] = static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * static_cast<double> (i) / kSineSize));
    }
    presetName = getPresets().front().name;
}

juce::StringArray DrumSynth::getPresetNames() { return getInstrumentPresetNames (getPresets()); }

juce::String DrumSynth::createState (int presetIndex)
{
    DrumSynth synth;
    synth.applyPreset (presetIndex);
    return encodeProcessorState (synth);
}

void DrumSynth::applyPreset (int presetIndex)
{
    if (!juce::isPositiveAndBelow (presetIndex, static_cast<int> (getPresets().size())))
        return;

    const InstrumentPreset& preset = getPresets()[static_cast<size_t> (presetIndex)];
    presetName = preset.name;
    applyInstrumentPreset (apvts, kParameters.data(), kParameters.size(), preset);
}

void DrumSynth::saveExtraState (juce::ValueTree& extra) { extra.setProperty ("preset", presetName, nullptr); }

void DrumSynth::loadExtraState (const juce::ValueTree& extra) { presetName = extra["preset"].toString(); }

double DrumSynth::getTailLengthSeconds() const
{
    const float longest = juce::jmax (parameterValue (bodyDecay), parameterValue (noiseDecay), parameterValue (metalDecay));
    return static_cast<double> (longest * parameterValue (lengthScale)) * 0.0015;
}

void DrumSynth::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    voices = {};
    channelBend = {};
    channelPan = {};
    voiceCounter = 0;
}

float DrumSynth::parameterValue (size_t index) const noexcept { return parameters[index].load(); }

float DrumSynth::getDecayFactor (float milliseconds) const noexcept
{
    return std::exp (-kDecayDepth / (juce::jmax (0.5f, milliseconds) * static_cast<float> (sampleRate) * 0.001f));
}

DrumSynth::Settings DrumSynth::readSettings() const noexcept
{
    const float length = parameterValue (lengthScale);
    const float pitch = std::exp2 (parameterValue (finePitch) / 12.0f);
    const float spacingMs = parameterValue (burstSpacing);
    Settings settings{};
    settings.bodyLevel = parameterValue (bodyLevel);
    settings.bodyFrequency = parameterValue (bodyPitch) * pitch;
    settings.overtone = parameterValue (bodyOvertone);
    settings.sweepAmount = std::exp2 (parameterValue (sweepAmount) / 12.0f) - 1.0f;
    settings.sweepFactor = getDecayFactor (parameterValue (sweepTime) * 1.5f);
    settings.bodyFactor = getDecayFactor (parameterValue (bodyDecay) * length);
    settings.click = parameterValue (clickLevel);
    settings.clickFactor = getDecayFactor (kClickMs);
    settings.noiseLevel = parameterValue (noiseLevel);
    settings.noiseFilter = static_cast<NoiseFilter> (juce::roundToInt (parameterValue (noiseFilter)));
    settings.noiseTone = parameterValue (noiseTone) * pitch;
    settings.noiseResonance = parameterValue (noiseResonance);
    settings.noiseFactor = getDecayFactor (parameterValue (noiseDecay) * length);
    settings.noiseWidth = parameterValue (noiseWidth);
    settings.bursts = juce::roundToInt (parameterValue (noiseBursts));
    settings.burstSpacing = juce::jmax (1, juce::roundToInt (spacingMs * static_cast<float> (sampleRate) * 0.001f));
    settings.burstFactor = getDecayFactor (spacingMs * 1.6f);
    settings.metalLevel = parameterValue (metalLevel);
    settings.metalFrequency = parameterValue (metalPitch) * pitch;
    settings.metalTone = parameterValue (metalTone);
    settings.metalFactor = getDecayFactor (parameterValue (metalDecay) * length);
    settings.ringAmount = parameterValue (metalRing);
    settings.drive = parameterValue (drive);
    settings.keyTracking = parameterValue (keyTracking);
    settings.overlaps = parameterValue (overlap) > 0.5f;
    settings.velocityAmount = parameterValue (velocityAmount);
    settings.gain = parameterValue (outputGain);
    settings.fadeStep = 1.0f / (kFadeMs * static_cast<float> (sampleRate) * 0.001f);
    return settings;
}

void DrumSynth::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const Settings settings = readSettings();
    const auto render = [&] (int start, int end) noexcept
    {
        for (Voice& voice : voices)
        {
            if (voice.active)
            {
                renderVoice (voice, settings, buffer, start, end - start);
            }
        }
    };

    int position = 0;
    for (const juce::MidiMessageMetadata event : midi)
    {
        const int eventPosition = juce::jlimit (position, buffer.getNumSamples(), event.samplePosition);
        render (position, eventPosition);
        handleMidi (event.getMessage(), settings);
        position = eventPosition;
    }
    render (position, buffer.getNumSamples());
}

void DrumSynth::handleMidi (const juce::MidiMessage& message, const Settings& settings) noexcept
{
    const int channel = juce::jlimit (1, kNumChannels - 1, message.getChannel());
    const size_t index = static_cast<size_t> (channel);
    if (message.isNoteOn())
    {
        startVoice (message.getNoteNumber(), channel, message.getFloatVelocity(), settings);
        return;
    }
    if (message.isAllSoundOff())
    {
        for (Voice& voice : voices)
        {
            voice.fading = true;
        }
        return;
    }
    if (message.isPitchWheel())
    {
        const float range = channel == 1 ? kKeyboardBendRange : kMemberBendRange;
        channelBend[index] = static_cast<float> (message.getPitchWheelValue() - 8192) / 8192.0f * range;
    }
    if (message.isControllerOfType (10))
    {
        channelPan[index] = juce::jlimit (-1.0f, 1.0f, static_cast<float> (message.getControllerValue() - 64) / 63.0f);
    }
}

DrumSynth::Voice& DrumSynth::findFreeVoice() noexcept
{
    Voice* oldest = &voices.front();
    for (Voice& voice : voices)
    {
        if (!voice.active)
            return voice;

        if (voice.age < oldest->age)
        {
            oldest = &voice;
        }
    }
    return *oldest;
}

void DrumSynth::startVoice (int key, int channel, float velocity, const Settings& settings) noexcept
{
    for (Voice& voice : voices)
    {
        voice.fading = voice.fading || !settings.overlaps;
    }

    Voice& voice = findFreeVoice();
    voice = {};
    voice.active = true;
    voice.key = key;
    voice.channel = channel;
    voice.velocity = velocity;
    voice.bend = channelBend[static_cast<size_t> (channel)];
    voice.pan = channelPan[static_cast<size_t> (channel)];
    voice.body = 1.0f;
    voice.sweep = 1.0f;
    voice.click = 1.0f;
    voice.noise = 1.0f;
    voice.metal = 1.0f;
    voice.age = ++voiceCounter;
    voice.random = voiceCounter * 2654435761u | 1u;
}

DrumSynth::FilterCoefficients DrumSynth::createFilter (float frequency, float resonance) const noexcept
{
    const float limited = juce::jlimit (20.0f, juce::jmin (20000.0f, static_cast<float> (sampleRate) * 0.45f), frequency);
    const float g = std::tan (juce::MathConstants<float>::pi * limited / static_cast<float> (sampleRate));
    FilterCoefficients coefficients;
    coefficients.k = juce::jmap (std::sqrt (resonance), 1.414f, 0.08f);
    coefficients.a1 = 1.0f / (1.0f + g * (g + coefficients.k));
    coefficients.a2 = g * coefficients.a1;
    coefficients.a3 = g * coefficients.a2;
    return coefficients;
}

float DrumSynth::applyFilter (const FilterCoefficients& coefficients, FilterState& state, float input, NoiseFilter type) noexcept
{
    const float v3 = input - state.second;
    const float v1 = coefficients.a1 * state.first + coefficients.a2 * v3;
    const float v2 = state.second + coefficients.a2 * state.first + coefficients.a3 * v3;
    state.first = 2.0f * v1 - state.first;
    state.second = 2.0f * v2 - state.second;
    if (type == NoiseFilter::LowPass)
        return v2;
    if (type == NoiseFilter::BandPass)
        return coefficients.k * v1;

    return input - coefficients.k * v1 - v2;
}

float DrumSynth::readSine (float phase) const noexcept
{
    const float position = phase * static_cast<float> (kSineSize);
    const int index = juce::jlimit (0, kSineSize - 1, static_cast<int> (position));
    const float before = sine[static_cast<size_t> (index)];
    return before + (sine[static_cast<size_t> (index + 1)] - before) * (position - static_cast<float> (index));
}

void DrumSynth::renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start,
                             int numSamples) const noexcept
{
    const float rate = static_cast<float> (sampleRate);
    const float semitones = static_cast<float> (voice.key - kCentreKey) * settings.keyTracking + voice.bend;
    const float ratio = std::exp2 (semitones / 12.0f);
    const float bodyStep = settings.bodyFrequency * ratio / rate;
    const FilterCoefficients noiseCoefficients = createFilter (settings.noiseTone * ratio, settings.noiseResonance);
    const FilterCoefficients metalCoefficients = createFilter (settings.metalTone, settings.ringAmount);
    const FilterCoefficients steepCoefficients = createFilter (settings.metalTone * 0.8f, 0.0f);
    std::array<float, kMetalPartials> metalSteps{};
    for (size_t i = 0; i < metalSteps.size(); ++i)
    {
        metalSteps[i] = juce::jlimit (0.00001f, 0.25f, settings.metalFrequency * ratio * kMetalRatios[i] / rate);
    }

    const bool hasNoise = settings.noiseLevel > 0.0f;
    const bool hasMetal = settings.metalLevel > 0.0f;
    const bool hasBody = settings.bodyLevel > 0.0f;
    const float velocity = 1.0f - settings.velocityAmount * (1.0f - voice.velocity);
    const float level = kOutputGain * settings.gain * velocity;
    const float driveGain = 1.0f + settings.drive * 9.0f;
    const float driveMix = juce::jmin (1.0f, settings.drive * 10.0f) / std::tanh (driveGain);
    const float dryMix = 1.0f - juce::jmin (1.0f, settings.drive * 10.0f);
    const float leftGain = level * juce::jmin (1.0f, 1.0f - voice.pan);
    const float rightGain = level * juce::jmin (1.0f, 1.0f + voice.pan);
    const bool stereo = buffer.getNumChannels() > 1;
    float* leftOutput = buffer.getWritePointer (0, start);
    float* rightOutput = buffer.getWritePointer (stereo ? 1 : 0, start);
    for (int sample = 0; sample < numSamples; ++sample)
    {
        float centre = 0.0f;
        if (hasBody)
        {
            const float step = juce::jmin (0.45f, bodyStep * (1.0f + settings.sweepAmount * voice.sweep));
            const float overtone = settings.overtone * voice.body * readSine (voice.overtonePhase);
            centre += (readSine (voice.bodyPhase) + overtone) / (1.0f + settings.overtone * 0.5f) * voice.body * settings.bodyLevel;
            voice.bodyPhase = wrap (voice.bodyPhase + step);
            voice.overtonePhase = wrap (voice.overtonePhase + juce::jmin (0.45f, step * kOvertoneRatio));
        }
        if (hasMetal)
        {
            float metal = 0.0f;
            for (size_t i = 0; i < metalSteps.size(); ++i)
            {
                float& phase = voice.metalPhases[i];
                metal +=
                    (phase < 0.5f ? 1.0f : -1.0f) + smoothStep (phase, metalSteps[i]) - smoothStep (wrap (phase + 0.5f), metalSteps[i]);
                phase = wrap (phase + metalSteps[i]);
            }
            metal = applyFilter (metalCoefficients, voice.metalStates[0], metal * 0.4f, NoiseFilter::HighPass);
            metal = applyFilter (steepCoefficients, voice.metalStates[1], metal, NoiseFilter::HighPass);
            centre += metal * voice.metal * settings.metalLevel;
        }

        const float first = toBipolar (nextRandom (voice.random));
        const float second = toBipolar (nextRandom (voice.random));
        centre += first * voice.click * settings.click;
        std::array<float, 2> signal{centre, centre};
        if (hasNoise)
        {
            const std::array<float, 2> noise{first, first + (second - first) * settings.noiseWidth};
            for (size_t channel = 0; channel < signal.size(); ++channel)
            {
                signal[channel] += applyFilter (noiseCoefficients, voice.noiseStates[channel], noise[channel], settings.noiseFilter) *
                                   voice.noise * settings.noiseLevel;
            }
        }
        for (float& value : signal)
        {
            value = settings.drive > 0.0f ? value * dryMix + std::tanh (value * driveGain) * driveMix : value;
            value *= voice.fade;
        }
        leftOutput[sample] += stereo ? signal[0] * leftGain : (signal[0] * leftGain + signal[1] * rightGain) * 0.5f;
        if (stereo)
        {
            rightOutput[sample] += signal[1] * rightGain;
        }

        const bool isBursting = voice.burst < settings.bursts - 1;
        voice.body *= settings.bodyFactor;
        voice.sweep *= settings.sweepFactor;
        voice.click *= settings.clickFactor;
        voice.metal *= settings.metalFactor;
        voice.noise *= isBursting ? settings.burstFactor : settings.noiseFactor;
        ++voice.burstCounter;
        if (isBursting && voice.burstCounter >= settings.burstSpacing)
        {
            voice.noise = 1.0f;
            voice.burstCounter = 0;
            ++voice.burst;
        }
        if (voice.fading)
        {
            voice.fade -= settings.fadeStep;
        }

        const bool rings = (hasBody && voice.body > kSilence) || (hasMetal && voice.metal > kSilence) ||
                           (hasNoise && (isBursting || voice.noise > kSilence)) || (settings.click > 0.0f && voice.click > kSilence);
        if (!rings || voice.fade <= 0.0f)
        {
            voice.active = false;
            return;
        }
    }
}
} // namespace syntra
