#include "instruments/Synth.h"

namespace syntra
{
namespace
{
    constexpr int kControlInterval = 16;
    constexpr float kMemberBendRange = 48.0f;
    constexpr float kKeyboardBendRange = 2.0f;
    constexpr float kVoiceGain = 0.3f;
    constexpr float kEnvelopeOctaves = 7.0f;
    constexpr float kLfoOctaves = 4.0f;
    constexpr float kSilence = 0.0001f;

    enum ParameterIndex : size_t
    {
        osc1Wave,
        osc1Level,
        osc1Semi,
        osc1Fine,
        osc1Width,
        osc2Wave,
        osc2Level,
        osc2Semi,
        osc2Fine,
        osc2Width,
        subLevel,
        noiseLevel,
        unisonVoices,
        unisonDetune,
        unisonSpread,
        filterType,
        filterCutoff,
        filterResonance,
        filterEnvelope,
        filterKey,
        filterDrive,
        ampAttack,
        ampDecay,
        ampSustain,
        ampRelease,
        filterAttack,
        filterDecay,
        filterSustain,
        filterRelease,
        lfoWave,
        lfoRate,
        lfoPitch,
        lfoFilter,
        lfoVolume,
        voiceMode,
        glideTime,
        velocityAmount,
        outputGain
    };

    struct ParameterSpec
    {
        const char* id;
        const char* name;
        float minimum;
        float maximum;
        float interval;
        float centre;
        float initial;
        const char* unit;
        const char* choices;
    };

    constexpr const char* kWaves = "Saw|Square|Triangle|Sine";
    constexpr const char* kLfoWaves = "Sine|Triangle|Saw|Square|Random";
    constexpr const char* kFilters = "Off|Low pass 12|Low pass 24|High pass 12|High pass 24|Band pass|Notch";
    constexpr const char* kModes = "Poly|Mono|Legato";

    constexpr std::array<ParameterSpec, Synth::kNumParameters> kParameters{
        {{"osc1_wave", "Osc 1 wave", 0.0f, 3.0f, 1.0f, 0.0f, 0.0f, "", kWaves},
         {"osc1_level", "Osc 1 level", 0.0f, 1.0f, 0.0f, 0.0f, 0.8f, "", nullptr},
         {"osc1_semi", "Osc 1 pitch", -36.0f, 36.0f, 1.0f, 0.0f, 0.0f, "st", nullptr},
         {"osc1_fine", "Osc 1 fine", -100.0f, 100.0f, 0.0f, 0.0f, 0.0f, "ct", nullptr},
         {"osc1_width", "Osc 1 pulse width", 0.05f, 0.95f, 0.0f, 0.0f, 0.5f, "", nullptr},
         {"osc2_wave", "Osc 2 wave", 0.0f, 3.0f, 1.0f, 0.0f, 0.0f, "", kWaves},
         {"osc2_level", "Osc 2 level", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"osc2_semi", "Osc 2 pitch", -36.0f, 36.0f, 1.0f, 0.0f, 0.0f, "st", nullptr},
         {"osc2_fine", "Osc 2 fine", -100.0f, 100.0f, 0.0f, 0.0f, 7.0f, "ct", nullptr},
         {"osc2_width", "Osc 2 pulse width", 0.05f, 0.95f, 0.0f, 0.0f, 0.5f, "", nullptr},
         {"sub_level", "Sub level", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"noise_level", "Noise level", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"unison_voices", "Unison voices", 1.0f, 7.0f, 1.0f, 0.0f, 1.0f, "", nullptr},
         {"unison_detune", "Unison detune", 0.0f, 100.0f, 0.0f, 25.0f, 20.0f, "ct", nullptr},
         {"unison_spread", "Unison spread", 0.0f, 1.0f, 0.0f, 0.0f, 0.6f, "", nullptr},
         {"filter_type", "Filter type", 0.0f, 6.0f, 1.0f, 0.0f, 2.0f, "", kFilters},
         {"filter_cutoff", "Filter cutoff", 20.0f, 20000.0f, 0.0f, 900.0f, 8000.0f, "Hz", nullptr},
         {"filter_resonance", "Filter resonance", 0.0f, 1.0f, 0.0f, 0.0f, 0.1f, "", nullptr},
         {"filter_env", "Filter envelope amount", -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"filter_key", "Filter key tracking", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"filter_drive", "Drive", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"amp_attack", "Volume attack", 0.0f, 10000.0f, 0.0f, 400.0f, 2.0f, "ms", nullptr},
         {"amp_decay", "Volume decay", 0.0f, 10000.0f, 0.0f, 400.0f, 400.0f, "ms", nullptr},
         {"amp_sustain", "Volume sustain", 0.0f, 1.0f, 0.0f, 0.0f, 0.8f, "", nullptr},
         {"amp_release", "Volume release", 0.0f, 10000.0f, 0.0f, 400.0f, 150.0f, "ms", nullptr},
         {"filter_attack", "Filter attack", 0.0f, 10000.0f, 0.0f, 400.0f, 2.0f, "ms", nullptr},
         {"filter_decay", "Filter decay", 0.0f, 10000.0f, 0.0f, 400.0f, 400.0f, "ms", nullptr},
         {"filter_sustain", "Filter sustain", 0.0f, 1.0f, 0.0f, 0.0f, 0.3f, "", nullptr},
         {"filter_release", "Filter release", 0.0f, 10000.0f, 0.0f, 400.0f, 200.0f, "ms", nullptr},
         {"lfo_wave", "LFO wave", 0.0f, 4.0f, 1.0f, 0.0f, 0.0f, "", kLfoWaves},
         {"lfo_rate", "LFO rate", 0.05f, 30.0f, 0.0f, 4.0f, 5.0f, "Hz", nullptr},
         {"lfo_pitch", "LFO to pitch", 0.0f, 12.0f, 0.0f, 1.0f, 0.0f, "st", nullptr},
         {"lfo_filter", "LFO to filter", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"lfo_volume", "LFO to volume", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
         {"voice_mode", "Voice mode", 0.0f, 2.0f, 1.0f, 0.0f, 0.0f, "", kModes},
         {"glide", "Glide", 0.0f, 2000.0f, 0.0f, 150.0f, 0.0f, "ms", nullptr},
         {"velocity", "Velocity to volume", 0.0f, 1.0f, 0.0f, 0.0f, 0.7f, "", nullptr},
         {"gain", "Gain", 0.0f, 2.0f, 0.0f, 0.0f, 1.0f, "", nullptr}}};

    struct Preset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> values;
    };

    const std::vector<Preset>& getPresets()
    {
        static const std::vector<Preset> presets{{"Init", {}},
                                                 {"Round bass",
                                                  {{"gain", 1.4f},
                                                   {"osc1_wave", 1.0f},
                                                   {"osc1_level", 0.6f},
                                                   {"sub_level", 0.7f},
                                                   {"filter_cutoff", 260.0f},
                                                   {"filter_env", 0.35f},
                                                   {"filter_decay", 220.0f},
                                                   {"filter_sustain", 0.1f},
                                                   {"filter_drive", 0.2f},
                                                   {"amp_sustain", 0.7f},
                                                   {"amp_release", 80.0f},
                                                   {"voice_mode", 1.0f}}},
                                                 {"Reese bass",
                                                  {{"gain", 1.5f},
                                                   {"osc1_level", 0.7f},
                                                   {"osc2_level", 0.7f},
                                                   {"osc1_fine", -14.0f},
                                                   {"osc2_fine", 14.0f},
                                                   {"sub_level", 0.4f},
                                                   {"filter_cutoff", 700.0f},
                                                   {"filter_resonance", 0.2f},
                                                   {"filter_drive", 0.35f},
                                                   {"amp_sustain", 1.0f},
                                                   {"lfo_rate", 0.3f},
                                                   {"lfo_filter", 0.15f},
                                                   {"voice_mode", 2.0f},
                                                   {"glide", 60.0f}}},
                                                 {"Acid line",
                                                  {{"gain", 1.9f},
                                                   {"filter_cutoff", 320.0f},
                                                   {"filter_resonance", 0.82f},
                                                   {"filter_env", 0.5f},
                                                   {"filter_decay", 260.0f},
                                                   {"filter_sustain", 0.0f},
                                                   {"filter_drive", 0.45f},
                                                   {"amp_sustain", 0.6f},
                                                   {"amp_release", 60.0f},
                                                   {"voice_mode", 2.0f},
                                                   {"glide", 70.0f}}},
                                                 {"Super saw",
                                                  {{"gain", 0.8f},
                                                   {"osc1_level", 0.8f},
                                                   {"osc2_level", 0.5f},
                                                   {"osc2_semi", 12.0f},
                                                   {"unison_voices", 7.0f},
                                                   {"unison_detune", 28.0f},
                                                   {"unison_spread", 0.9f},
                                                   {"filter_cutoff", 12000.0f},
                                                   {"amp_release", 350.0f}}},
                                                 {"Soft lead",
                                                  {{"osc1_wave", 2.0f},
                                                   {"osc2_wave", 1.0f},
                                                   {"osc2_level", 0.25f},
                                                   {"filter_cutoff", 3500.0f},
                                                   {"filter_env", 0.15f},
                                                   {"lfo_rate", 5.2f},
                                                   {"lfo_pitch", 0.12f},
                                                   {"amp_attack", 12.0f},
                                                   {"amp_release", 250.0f},
                                                   {"voice_mode", 2.0f},
                                                   {"glide", 45.0f}}},
                                                 {"Pluck",
                                                  {{"gain", 1.3f},
                                                   {"osc2_level", 0.4f},
                                                   {"osc2_wave", 1.0f},
                                                   {"unison_voices", 3.0f},
                                                   {"unison_detune", 12.0f},
                                                   {"filter_cutoff", 500.0f},
                                                   {"filter_env", 0.55f},
                                                   {"filter_decay", 280.0f},
                                                   {"filter_sustain", 0.0f},
                                                   {"filter_key", 0.4f},
                                                   {"amp_decay", 700.0f},
                                                   {"amp_sustain", 0.0f},
                                                   {"amp_release", 300.0f}}},
                                                 {"Warm pad",
                                                  {{"gain", 0.8f},
                                                   {"osc2_level", 0.7f},
                                                   {"unison_voices", 5.0f},
                                                   {"unison_detune", 18.0f},
                                                   {"unison_spread", 1.0f},
                                                   {"filter_cutoff", 1100.0f},
                                                   {"filter_env", 0.15f},
                                                   {"filter_attack", 1200.0f},
                                                   {"filter_sustain", 0.6f},
                                                   {"amp_attack", 600.0f},
                                                   {"amp_sustain", 0.9f},
                                                   {"amp_release", 1600.0f},
                                                   {"lfo_rate", 0.25f},
                                                   {"lfo_filter", 0.1f}}},
                                                 {"Electric keys",
                                                  {{"gain", 1.7f},
                                                   {"osc1_wave", 3.0f},
                                                   {"osc2_wave", 3.0f},
                                                   {"osc2_semi", 24.0f},
                                                   {"osc2_level", 0.18f},
                                                   {"osc2_fine", 3.0f},
                                                   {"filter_drive", 0.15f},
                                                   {"amp_decay", 2200.0f},
                                                   {"amp_sustain", 0.15f},
                                                   {"amp_release", 350.0f},
                                                   {"lfo_rate", 4.5f},
                                                   {"lfo_volume", 0.2f}}},
                                                 {"Organ",
                                                  {{"gain", 0.55f},
                                                   {"osc1_wave", 3.0f},
                                                   {"osc2_wave", 3.0f},
                                                   {"osc2_semi", 12.0f},
                                                   {"osc2_fine", 0.0f},
                                                   {"osc2_level", 0.6f},
                                                   {"sub_level", 0.6f},
                                                   {"amp_attack", 4.0f},
                                                   {"amp_sustain", 1.0f},
                                                   {"amp_release", 50.0f},
                                                   {"lfo_rate", 6.5f},
                                                   {"lfo_pitch", 0.06f},
                                                   {"velocity", 0.0f}}},
                                                 {"Chip lead",
                                                  {{"gain", 0.85f},
                                                   {"osc1_wave", 1.0f},
                                                   {"osc1_width", 0.25f},
                                                   {"filter_type", 0.0f},
                                                   {"amp_attack", 0.0f},
                                                   {"amp_decay", 120.0f},
                                                   {"amp_sustain", 0.6f},
                                                   {"amp_release", 30.0f},
                                                   {"lfo_wave", 1.0f},
                                                   {"lfo_rate", 6.0f},
                                                   {"lfo_pitch", 0.15f}}},
                                                 {"Noise sweep",
                                                  {{"gain", 1.8f},
                                                   {"osc1_level", 0.0f},
                                                   {"noise_level", 0.8f},
                                                   {"filter_type", 5.0f},
                                                   {"filter_cutoff", 250.0f},
                                                   {"filter_resonance", 0.5f},
                                                   {"filter_env", 0.8f},
                                                   {"filter_attack", 3500.0f},
                                                   {"filter_sustain", 1.0f},
                                                   {"amp_attack", 1500.0f},
                                                   {"amp_sustain", 1.0f},
                                                   {"amp_release", 900.0f}}}};
        return presets;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (const ParameterSpec& spec : kParameters)
        {
            const juce::ParameterID id (spec.id, 1);
            if (spec.choices != nullptr)
            {
                layout.add (std::make_unique<juce::AudioParameterChoice> (
                    id, spec.name, juce::StringArray::fromTokens (spec.choices, "|", ""), static_cast<int> (spec.initial)));
                continue;
            }

            juce::NormalisableRange<float> range (spec.minimum, spec.maximum, spec.interval);
            if (spec.centre > 0.0f)
            {
                range.setSkewForCentre (spec.centre);
            }
            layout.add (std::make_unique<juce::AudioParameterFloat> (id, spec.name, range, spec.initial,
                                                                     juce::AudioParameterFloatAttributes().withLabel (spec.unit)));
        }

        return layout;
    }

    float wrap (float phase) noexcept { return phase >= 1.0f ? phase - 1.0f : phase; }

    float smoothStep (float phase, float step) noexcept
    {
        if (phase < step)
        {
            const float t = phase / step;
            return t + t - t * t - 1.0f;
        }
        if (phase > 1.0f - step)
        {
            const float t = (phase - 1.0f) / step;
            return t * t + t + t + 1.0f;
        }

        return 0.0f;
    }

    float smoothCorner (float phase, float step) noexcept
    {
        const float distance = juce::jmin (phase, 1.0f - phase) / step;
        if (distance >= 1.0f)
            return 0.0f;

        const float rest = 1.0f - distance;
        return rest * rest * rest / 6.0f;
    }

    juce::uint32 nextRandom (juce::uint32& state) noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    float toBipolar (juce::uint32 value) noexcept { return static_cast<float> (value >> 8) / 8388608.0f - 1.0f; }
} // namespace

Synth::Synth() : BuiltinProcessor (kTypeId, ProcessorKind::Instrument, defaultBuses (ProcessorKind::Instrument), createLayout())
{
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        parameters[i] = apvts.getRawParameterValue (kParameters[i].id);
    }
    for (size_t i = 0; i < sine.size(); ++i)
    {
        sine[i] = static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * static_cast<double> (i) / kSineSize));
    }
    presetName = getPresets().front().name;
}

juce::StringArray Synth::getPresetNames()
{
    juce::StringArray names;
    for (const Preset& preset : getPresets())
    {
        names.add (preset.name);
    }

    return names;
}

juce::String Synth::createState (int presetIndex)
{
    Synth synth;
    synth.applyPreset (presetIndex);
    return encodeProcessorState (synth);
}

void Synth::applyPreset (int presetIndex)
{
    if (!juce::isPositiveAndBelow (presetIndex, static_cast<int> (getPresets().size())))
        return;

    const Preset& preset = getPresets()[static_cast<size_t> (presetIndex)];
    presetName = preset.name;
    for (const ParameterSpec& spec : kParameters)
    {
        juce::RangedAudioParameter* parameter = apvts.getParameter (spec.id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (spec.initial));
    }
    for (const std::pair<const char*, float>& value : preset.values)
    {
        juce::RangedAudioParameter* parameter = apvts.getParameter (value.first);
        jassert (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value.second));
    }
}

void Synth::saveExtraState (juce::ValueTree& extra) { extra.setProperty ("preset", presetName, nullptr); }

void Synth::loadExtraState (const juce::ValueTree& extra) { presetName = extra["preset"].toString(); }

double Synth::getTailLengthSeconds() const { return static_cast<double> (parameterValue (ampRelease)) * 0.001; }

void Synth::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    voices = {};
    channelBend = {};
    channelPan = {};
    numHeldNotes = 0;
    voiceCounter = 0;
    lastPitch = -1.0f;
}

float Synth::parameterValue (size_t index) const noexcept { return parameters[index]->load (std::memory_order_relaxed); }

Synth::EnvelopeSettings Synth::readEnvelope (size_t firstIndex) const noexcept
{
    const float samplesPerMs = static_cast<float> (sampleRate * 0.001);
    const auto getFactor = [samplesPerMs] (float milliseconds) noexcept
    { return 1.0f - std::exp (-5.0f / (juce::jmax (2.0f, milliseconds) * samplesPerMs)); };
    return {1.0f / (juce::jmax (0.5f, parameterValue (firstIndex)) * samplesPerMs), getFactor (parameterValue (firstIndex + 1)),
            parameterValue (firstIndex + 2), getFactor (parameterValue (firstIndex + 3))};
}

Synth::Settings Synth::readSettings() const noexcept
{
    Settings settings{};
    const std::array<size_t, 2> firstIndex{osc1Wave, osc2Wave};
    for (size_t i = 0; i < settings.oscillators.size(); ++i)
    {
        const float semitones = parameterValue (firstIndex[i] + 2) + parameterValue (firstIndex[i] + 3) * 0.01f;
        settings.oscillators[i] = {static_cast<Wave> (juce::roundToInt (parameterValue (firstIndex[i]))), std::exp2 (semitones / 12.0f),
                                   parameterValue (firstIndex[i] + 4)};
    }
    settings.mix = {parameterValue (osc1Level), parameterValue (osc2Level), parameterValue (subLevel), parameterValue (noiseLevel)};

    settings.unison = juce::jlimit (1, kMaxUnison, juce::roundToInt (parameterValue (unisonVoices)));
    const float unisonGain = 1.0f / std::sqrt (static_cast<float> (settings.unison));
    for (int i = 0; i < settings.unison; ++i)
    {
        const size_t index = static_cast<size_t> (i);
        const float position = settings.unison > 1 ? 2.0f * static_cast<float> (i) / static_cast<float> (settings.unison - 1) - 1.0f : 0.0f;
        const float angle = (position * parameterValue (unisonSpread) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        settings.unisonRatio[index] = std::exp2 (position * parameterValue (unisonDetune) / 1200.0f);
        settings.unisonLeft[index] = std::cos (angle) * juce::MathConstants<float>::sqrt2 * unisonGain;
        settings.unisonRight[index] = std::sin (angle) * juce::MathConstants<float>::sqrt2 * unisonGain;
    }

    settings.filter = static_cast<FilterType> (juce::roundToInt (parameterValue (filterType)));
    settings.cutoff = std::log2 (juce::jmax (20.0f, parameterValue (filterCutoff)));
    settings.resonance = parameterValue (filterResonance);
    settings.filterEnvelope = parameterValue (filterEnvelope) * kEnvelopeOctaves;
    settings.filterKey = parameterValue (filterKey);
    settings.drive = parameterValue (filterDrive);
    settings.amp = readEnvelope (ampAttack);
    settings.filterEnv = readEnvelope (filterAttack);

    const float controlRate = static_cast<float> (sampleRate) / static_cast<float> (kControlInterval);
    settings.lfoWave = juce::roundToInt (parameterValue (lfoWave));
    settings.lfoStep = parameterValue (lfoRate) / controlRate;
    settings.lfoPitch = parameterValue (lfoPitch);
    settings.lfoFilter = parameterValue (lfoFilter) * kLfoOctaves;
    settings.lfoVolume = parameterValue (lfoVolume);
    settings.mode = static_cast<Mode> (juce::roundToInt (parameterValue (voiceMode)));
    settings.glideSteps = parameterValue (glideTime) * 0.001f * controlRate;
    settings.velocityAmount = parameterValue (velocityAmount);
    settings.gain = parameterValue (outputGain);
    return settings;
}

void Synth::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const Settings settings = readSettings();
    if (settings.mode != lastMode)
    {
        lastMode = settings.mode;
        releaseAll (false);
    }

    const auto render = [&] (int start, int end) noexcept
    {
        for (Voice& voice : voices)
        {
            if (voice.amp.stage != Stage::Off)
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

void Synth::handleMidi (const juce::MidiMessage& message, const Settings& settings) noexcept
{
    const int channel = juce::jlimit (1, kNumChannels - 1, message.getChannel());
    if (message.isNoteOn())
    {
        noteOn ({message.getNoteNumber(), channel, message.getFloatVelocity()}, settings);
        return;
    }
    if (message.isNoteOff())
    {
        noteOff (message.getNoteNumber(), channel, settings);
        return;
    }
    if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        releaseAll (message.isAllSoundOff());
        return;
    }

    const size_t index = static_cast<size_t> (channel);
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

void Synth::noteOn (const HeldNote& note, const Settings& settings) noexcept
{
    if (settings.mode == Mode::Poly)
    {
        startVoice (findFreeVoice(), note, settings, true);
        return;
    }

    if (numHeldNotes == kMaxHeldNotes)
    {
        std::copy (heldNotes.begin() + 1, heldNotes.end(), heldNotes.begin());
        --numHeldNotes;
    }
    heldNotes[static_cast<size_t> (numHeldNotes)] = note;
    ++numHeldNotes;
    startVoice (voices.front(), note, settings, settings.mode == Mode::Mono || !voices.front().held);
}

void Synth::noteOff (int key, int channel, const Settings& settings) noexcept
{
    if (settings.mode == Mode::Poly)
    {
        for (Voice& voice : voices)
        {
            if (voice.held && voice.key == key && voice.channel == channel)
            {
                voice.held = false;
                voice.amp.release();
                voice.filter.release();
            }
        }
        return;
    }

    int kept = 0;
    for (int i = 0; i < numHeldNotes; ++i)
    {
        const HeldNote note = heldNotes[static_cast<size_t> (i)];
        if (note.key != key || note.channel != channel)
        {
            heldNotes[static_cast<size_t> (kept)] = note;
            ++kept;
        }
    }
    numHeldNotes = kept;

    Voice& voice = voices.front();
    if (!voice.held || voice.key != key || voice.channel != channel)
        return;
    if (numHeldNotes > 0)
    {
        startVoice (voice, heldNotes[static_cast<size_t> (numHeldNotes - 1)], settings, false);
        return;
    }

    voice.held = false;
    voice.amp.release();
    voice.filter.release();
}

void Synth::releaseAll (bool quickly) noexcept
{
    numHeldNotes = 0;
    for (Voice& voice : voices)
    {
        voice.held = false;
        voice.stopping = voice.stopping || quickly;
        voice.amp.release();
        voice.filter.release();
    }
}

Synth::Voice& Synth::findFreeVoice() noexcept
{
    Voice* best = &voices.front();
    for (Voice& voice : voices)
    {
        if (voice.amp.stage == Stage::Off)
            return voice;

        const bool releasedFirst = !voice.held && best->held;
        const bool olderOfSameKind = voice.held == best->held && voice.age < best->age;
        if (releasedFirst || olderOfSameKind)
        {
            best = &voice;
        }
    }

    return *best;
}

void Synth::startVoice (Voice& voice, const HeldNote& note, const Settings& settings, bool retrigger) noexcept
{
    const bool silent = voice.amp.stage == Stage::Off;
    if (silent)
    {
        voice = {};
        voice.noise = (voiceCounter + 1) * 2654435761u | 1u;
        for (size_t oscillator = 0; oscillator < voice.phases.size(); ++oscillator)
        {
            for (size_t i = 0; i < voice.phases[oscillator].size(); ++i)
            {
                voice.phases[oscillator][i] = settings.unison > 1 ? static_cast<float> (nextRandom (voice.noise) >> 8) / 16777216.0f : 0.5f;
            }
        }
        voice.mix = settings.mix;
        voice.cutoff = settings.cutoff;
        voice.lfoRandom = toBipolar (nextRandom (voice.noise));
    }

    const size_t channel = static_cast<size_t> (note.channel);
    const float pitch = static_cast<float> (note.key);
    const bool glides = settings.glideSteps >= 1.0f && lastPitch >= 0.0f;
    const float start = silent || settings.mode == Mode::Poly ? lastPitch : voice.pitch;
    voice.key = note.key;
    voice.channel = note.channel;
    voice.held = true;
    voice.stopping = false;
    voice.targetPitch = pitch;
    voice.pitch = glides ? start : pitch;
    voice.glideStep = glides ? (pitch - start) / settings.glideSteps : 0.0f;
    voice.bend = channelBend[channel];
    voice.pan = channelPan[channel];
    voice.age = ++voiceCounter;
    voice.controlCounter = 0;
    lastPitch = pitch;
    if (retrigger)
    {
        voice.velocity = note.velocity;
        voice.amp.stage = Stage::Attack;
        voice.filter.stage = Stage::Attack;
        voice.filter.level = silent ? 0.0f : voice.filter.level;
    }
}

float Synth::Envelope::advance (const EnvelopeSettings& settings) noexcept
{
    switch (stage)
    {
    case Stage::Off:
        return 0.0f;
    case Stage::Attack:
        level += settings.attackStep;
        if (level >= 1.0f)
        {
            level = 1.0f;
            stage = Stage::Decay;
        }
        return level;
    case Stage::Decay:
        level += (settings.sustain - level) * settings.decayFactor;
        return level;
    case Stage::Release:
        level -= level * settings.releaseFactor;
        if (level < kSilence)
        {
            level = 0.0f;
            stage = Stage::Off;
        }
        return level;
    }

    return 0.0f;
}

void Synth::Envelope::release() noexcept
{
    if (stage != Stage::Off)
    {
        stage = Stage::Release;
    }
}

float Synth::readSine (float phase) const noexcept
{
    const float position = phase * static_cast<float> (kSineSize);
    const int index = juce::jlimit (0, kSineSize - 1, static_cast<int> (position));
    const float before = sine[static_cast<size_t> (index)];
    return before + (sine[static_cast<size_t> (index + 1)] - before) * (position - static_cast<float> (index));
}

float Synth::readWave (const OscillatorSettings& oscillator, float phase, float step) const noexcept
{
    switch (oscillator.wave)
    {
    case Wave::Saw:
        return 2.0f * phase - 1.0f - smoothStep (phase, step);
    case Wave::Square:
    {
        const float width = oscillator.width;
        const float level = phase < width ? 1.0f : -1.0f;
        return level + smoothStep (phase, step) - smoothStep (wrap (phase + 1.0f - width), step) - (2.0f * width - 1.0f);
    }
    case Wave::Triangle:
        return 1.0f - 4.0f * std::abs (phase - 0.5f) +
               8.0f * step * (smoothCorner (phase, step) - smoothCorner (wrap (phase + 0.5f), step));
    case Wave::Sine:
        return readSine (phase);
    }

    return 0.0f;
}

float Synth::advanceLfo (Voice& voice, const Settings& settings) const noexcept
{
    const float phase = voice.lfoPhase;
    voice.lfoPhase += settings.lfoStep;
    if (voice.lfoPhase >= 1.0f)
    {
        voice.lfoPhase -= 1.0f;
        voice.lfoRandom = toBipolar (nextRandom (voice.noise));
    }

    switch (settings.lfoWave)
    {
    case 0:
        return readSine (phase);
    case 1:
        return 1.0f - 4.0f * std::abs (wrap (phase + 0.25f) - 0.5f);
    case 2:
        return 1.0f - 2.0f * phase;
    case 3:
        return phase < 0.5f ? 1.0f : -1.0f;
    default:
        return voice.lfoRandom;
    }
}

void Synth::updateControl (Voice& voice, const Settings& settings) const noexcept
{
    voice.pitch += voice.glideStep;
    const bool arrived = voice.glideStep >= 0.0f ? voice.pitch >= voice.targetPitch : voice.pitch <= voice.targetPitch;
    if (arrived)
    {
        voice.pitch = voice.targetPitch;
        voice.glideStep = 0.0f;
    }
    if (voice.held)
    {
        voice.bend = channelBend[static_cast<size_t> (voice.channel)];
        voice.pan = channelPan[static_cast<size_t> (voice.channel)];
    }

    const float lfo = advanceLfo (voice, settings);
    const float semitones = voice.pitch + voice.bend + lfo * settings.lfoPitch - 69.0f;
    const float base = 440.0f * std::exp2 (semitones / 12.0f) / static_cast<float> (sampleRate);
    for (size_t oscillator = 0; oscillator < settings.oscillators.size(); ++oscillator)
    {
        for (size_t i = 0; i < static_cast<size_t> (settings.unison); ++i)
        {
            voice.steps[oscillator][i] =
                juce::jlimit (0.000001f, 0.45f, base * settings.oscillators[oscillator].ratio * settings.unisonRatio[i]);
        }
    }
    voice.subStep = juce::jlimit (0.000001f, 0.45f, base * 0.5f);
    for (size_t i = 0; i < voice.mix.size(); ++i)
    {
        voice.mix[i] += (settings.mix[i] - voice.mix[i]) * 0.15f;
    }
    voice.tremolo = 1.0f - settings.lfoVolume * (0.5f - 0.5f * lfo);
    updateFilter (voice, settings, lfo);
}

void Synth::updateFilter (Voice& voice, const Settings& settings, float lfo) const noexcept
{
    if (settings.filter == FilterType::Off)
        return;

    voice.cutoff += (settings.cutoff - voice.cutoff) * 0.15f;
    const float octaves = voice.cutoff + voice.filter.level * settings.filterEnvelope +
                          (voice.pitch + voice.bend - 60.0f) / 12.0f * settings.filterKey + lfo * settings.lfoFilter;
    const float highest = juce::jmin (20000.0f, static_cast<float> (sampleRate) * 0.45f);
    const float frequency = juce::jlimit (20.0f, highest, std::exp2 (juce::jlimit (0.0f, 16.0f, octaves)));
    const float g = std::tan (juce::MathConstants<float>::pi * frequency / static_cast<float> (sampleRate));

    const bool steep = settings.filter == FilterType::LowPass24 || settings.filter == FilterType::HighPass24;
    const float damping = juce::jmap (std::sqrt (settings.resonance), steep ? 0.765f : 1.414f, 0.06f);
    const std::array<float, 2> k{damping, 1.848f};
    for (size_t i = 0; i < k.size(); ++i)
    {
        FilterCoefficients& coefficients = voice.coefficients[i];
        coefficients.k = k[i];
        coefficients.a1 = 1.0f / (1.0f + g * (g + k[i]));
        coefficients.a2 = g * coefficients.a1;
        coefficients.a3 = g * coefficients.a2;
    }
}

float Synth::applyFilter (const FilterCoefficients& coefficients, FilterState& state, float input, FilterType type) noexcept
{
    const float v3 = input - state.second;
    const float v1 = coefficients.a1 * state.first + coefficients.a2 * v3;
    const float v2 = state.second + coefficients.a2 * state.first + coefficients.a3 * v3;
    state.first = 2.0f * v1 - state.first;
    state.second = 2.0f * v2 - state.second;
    switch (type)
    {
    case FilterType::LowPass12:
    case FilterType::LowPass24:
        return v2;
    case FilterType::HighPass12:
    case FilterType::HighPass24:
        return input - coefficients.k * v1 - v2;
    case FilterType::BandPass:
        return coefficients.k * v1;
    case FilterType::Notch:
        return input - coefficients.k * v1;
    case FilterType::Off:
        return input;
    }

    return input;
}

void Synth::renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start, int numSamples) const noexcept
{
    const size_t unison = static_cast<size_t> (settings.unison);
    const bool steep = settings.filter == FilterType::LowPass24 || settings.filter == FilterType::HighPass24;
    const float velocity = 1.0f - settings.velocityAmount * (1.0f - voice.velocity);
    const float resonanceGain = settings.filter == FilterType::Off ? 1.0f : 1.0f / (1.0f + settings.resonance);
    const float level = kVoiceGain * settings.gain * velocity * resonanceGain;
    const float driveGain = 1.0f + settings.drive * 9.0f;
    const float driveMix = juce::jmin (1.0f, settings.drive * 10.0f) / std::sqrt (driveGain);
    const float dryMix = 1.0f - juce::jmin (1.0f, settings.drive * 10.0f);
    EnvelopeSettings amp = settings.amp;
    if (voice.stopping)
    {
        amp.releaseFactor = 1.0f - std::exp (-5.0f / (0.004f * static_cast<float> (sampleRate)));
    }

    const bool stereo = buffer.getNumChannels() > 1;
    float* leftOutput = buffer.getWritePointer (0, start);
    float* rightOutput = buffer.getWritePointer (stereo ? 1 : 0, start);
    for (int sample = 0; sample < numSamples; ++sample)
    {
        if (voice.controlCounter == 0)
        {
            updateControl (voice, settings);
            voice.controlCounter = kControlInterval;
        }
        --voice.controlCounter;

        std::array<float, 2> signal{};
        for (size_t oscillator = 0; oscillator < settings.oscillators.size(); ++oscillator)
        {
            const float mix = voice.mix[oscillator];
            for (size_t i = 0; i < unison; ++i)
            {
                float& phase = voice.phases[oscillator][i];
                const float step = voice.steps[oscillator][i];
                if (mix > kSilence)
                {
                    const float value = readWave (settings.oscillators[oscillator], phase, step) * mix;
                    signal[0] += value * settings.unisonLeft[i];
                    signal[1] += value * settings.unisonRight[i];
                }
                phase = wrap (phase + step);
            }
        }

        const float extra = readSine (voice.subPhase) * voice.mix[2] + toBipolar (nextRandom (voice.noise)) * voice.mix[3];
        voice.subPhase = wrap (voice.subPhase + voice.subStep);
        for (size_t channel = 0; channel < signal.size(); ++channel)
        {
            float value = signal[channel] + extra;
            if (settings.drive > 0.0f)
            {
                value = value * dryMix + std::tanh (value * driveGain) * driveMix;
            }
            if (settings.filter != FilterType::Off)
            {
                value = applyFilter (voice.coefficients[0], voice.filterStates[channel][0], value, settings.filter);
            }
            if (steep)
            {
                value = applyFilter (voice.coefficients[1], voice.filterStates[channel][1], value, settings.filter);
            }
            signal[channel] = value;
        }

        voice.filter.advance (settings.filterEnv);
        const float gain = voice.amp.advance (amp) * voice.tremolo * level;
        const float left = signal[0] * gain * juce::jmin (1.0f, 1.0f - voice.pan);
        const float right = signal[1] * gain * juce::jmin (1.0f, 1.0f + voice.pan);
        leftOutput[sample] += stereo ? left : (left + right) * 0.5f;
        if (stereo)
        {
            rightOutput[sample] += right;
        }
        if (voice.amp.stage == Stage::Off)
            return;
    }
}
} // namespace syntra
