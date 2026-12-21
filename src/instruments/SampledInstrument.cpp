#include "instruments/SampledInstrument.h"

#include "instruments/SoundLibrary.h"

namespace syntra
{
namespace
{
    constexpr int kTickSamples = 32;
    constexpr float kMasterGain = 0.5f;
    constexpr float kSilence = 0.00001f;
    constexpr float kDecayRange = 11.5129f;
    constexpr float kShortestRelease = 0.008f;
    constexpr float kMemberBendRange = 48.0f;
    constexpr float kKeyboardBendRange = 2.0f;
    constexpr float kWheelVibrato = 0.5f;
    constexpr float kVibratoDepth = 100.0f;
    constexpr float kVibratoRate = 5.2f;
    constexpr float kOpenFilter = 19500.0f;
    constexpr double kReverbSeconds = 6.0;
    constexpr double kLongestRelease = 4.0;

    enum ParameterIndex : size_t
    {
        gainIndex,
        pitchIndex,
        attackIndex,
        releaseIndex,
        toneIndex,
        vibratoIndex,
        velocityIndex,
        reverbIndex
    };

    constexpr std::array<InstrumentParameter, SampledInstrument::kNumParameters> kParameters{{
        {"gain", "Gain", 0.0f, 2.0f, 0.0f, 0.0f, 1.0f, "", nullptr},
        {"pitch", "Pitch", -24.0f, 24.0f, 0.0f, 0.0f, 0.0f, "st", nullptr},
        {"attack", "Attack", 0.0f, 3000.0f, 0.0f, 300.0f, 0.0f, "ms", nullptr},
        {"release", "Release", 0.1f, 8.0f, 0.0f, 1.0f, 1.0f, "x", nullptr},
        {"tone", "Tone", 100.0f, 20000.0f, 0.0f, 2000.0f, 20000.0f, "Hz", nullptr},
        {"vibrato", "Vibrato", 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, "", nullptr},
        {"velocity", "Velocity", 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, "", nullptr},
        {"reverb", "Reverb", 0.0f, 1.0f, 0.0f, 0.0f, 0.2f, "", nullptr},
    }};

    float readSample (const float* data, int length, double position) noexcept
    {
        const int index = static_cast<int> (position);
        const float fraction = static_cast<float> (position - index);
        const float before = data[juce::jmax (0, index - 1)];
        const float current = data[index];
        const float next = data[juce::jmin (length - 1, index + 1)];
        const float after = data[juce::jmin (length - 1, index + 2)];
        const float slope = (next - before) * 0.5f;
        const float bend = before - 2.5f * current + 2.0f * next - 0.5f * after;
        const float twist = (after - before) * 0.5f + (current - next) * 1.5f;
        return ((twist * fraction + bend) * fraction + slope) * fraction + current;
    }

    float getWave (double seconds, float delay, float rate) noexcept
    {
        const double phase = (seconds - static_cast<double> (delay)) * static_cast<double> (rate);
        if (phase <= 0.0)
            return 0.0f;

        const float turn = static_cast<float> (phase + 0.25 - std::floor (phase + 0.25));
        return 1.0f - std::abs (turn * 4.0f - 2.0f);
    }
} // namespace

void SampledInstrument::Envelope::start (const ProgramEnvelope& envelope, int key, double sampleRate, bool usesDecibels) noexcept
{
    const float rate = static_cast<float> (sampleRate);
    const float distance = static_cast<float> (60 - key) / 1200.0f;
    isVolume = usesDecibels;
    stage = Stage::Delay;
    level = 0.0f;
    stageLeft = envelope.delay * rate;
    attack = envelope.attack * rate;
    hold = envelope.hold * std::exp2 (distance * envelope.keyToHold) * rate;
    sustain = envelope.sustain;
    releaseSamples = envelope.release * rate;
    decayRate = (isVolume ? kDecayRange : 1.0f) / juce::jmax (1.0f, envelope.decay * std::exp2 (distance * envelope.keyToDecay) * rate);
    advance (0.0f);
}

void SampledInstrument::Envelope::release (float samples) noexcept
{
    if (stage == Stage::Off)
        return;

    const float rate = (isVolume ? kDecayRange : 1.0f) / juce::jmax (1.0f, samples);
    releaseRate = stage == Stage::Release ? juce::jmax (releaseRate, rate) : rate;
    stage = Stage::Release;
}

void SampledInstrument::Envelope::advance (float samples) noexcept
{
    if (stage == Stage::Delay)
    {
        stageLeft -= samples;
        if (stageLeft > 0.0f)
            return;

        samples = -stageLeft;
        stageLeft = attack;
        stage = Stage::Attack;
    }
    if (stage == Stage::Attack)
    {
        stageLeft -= samples;
        if (stageLeft > 0.0f)
        {
            level = 1.0f - stageLeft / attack;
            return;
        }

        samples = -stageLeft;
        stageLeft = hold;
        level = 1.0f;
        stage = Stage::Hold;
    }
    if (stage == Stage::Hold)
    {
        stageLeft -= samples;
        if (stageLeft > 0.0f)
            return;

        samples = -stageLeft;
        stage = Stage::Decay;
    }
    if (stage == Stage::Decay)
    {
        level = isVolume ? level * std::exp (-decayRate * samples) : level - decayRate * samples;
        if (level <= sustain)
        {
            level = sustain;
            stage = Stage::Sustain;
        }
    }
    else if (stage == Stage::Release)
    {
        level = isVolume ? level * std::exp (-releaseRate * samples) : juce::jmax (0.0f, level - releaseRate * samples);
    }

    const bool canEnd = stage == Stage::Decay || stage == Stage::Sustain || stage == Stage::Release;
    if (isVolume && canEnd && level < kSilence)
    {
        level = 0.0f;
        stage = Stage::Off;
    }
}

SampledInstrument::SampledInstrument()
    : BuiltinProcessor (kTypeId, ProcessorKind::Instrument, defaultBuses (ProcessorKind::Instrument),
                        createInstrumentLayout (kParameters.data(), kParameters.size()))
{
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        parameters[i] = paramRef (kParameters[i].id);
    }
}

juce::String SampledInstrument::createState (int bank, int program)
{
    SampledInstrument instrument;
    instrument.bank = bank;
    instrument.program = program;
    return encodeProcessorState (instrument);
}

juce::String SampledInstrument::createState (const KeySounds& sounds)
{
    SampledInstrument instrument;
    instrument.keySounds = sounds;
    instrument.apvts.getParameter (kParameters[reverbIndex].id)->setValueNotifyingHost (0.0f);
    return encodeProcessorState (instrument);
}

int SampledInstrument::readBank (const juce::String& state) { return readSetting (state, "bank"); }

int SampledInstrument::readProgram (const juce::String& state) { return readSetting (state, "program"); }

int SampledInstrument::readSetting (const juce::String& state, const juce::Identifier& name)
{
    juce::MemoryBlock data;
    if (!data.fromBase64Encoding (state))
        return 0;

    const std::unique_ptr<juce::XmlElement> xml = getXmlFromBinary (data.getData(), static_cast<int> (data.getSize()));
    const juce::ValueTree tree = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();
    for (const juce::ValueTree& child : tree)
    {
        if (child.hasProperty (name))
            return child.getProperty (name);
    }
    return tree.getProperty (name, 0);
}

void SampledInstrument::setProgram (int newBank, int newProgram)
{
    keySounds.reset();
    bank = newBank;
    program = newProgram;
    const int index = SoundLibrary::findEntry (bank, program);
    presetName = index >= 0 ? listPresets()[index] : juce::String();
    reload();
}

void SampledInstrument::setKeySounds (const KeySounds& sounds)
{
    if (keySounds == sounds && published.load() != nullptr)
        return;

    keySounds = sounds;
    presetName = {};
    reload();
}

void SampledInstrument::reload() { publish (keySounds.has_value() ? keySounds->load() : SoundLibrary::getInstance().load (bank, program)); }

void SampledInstrument::publish (std::shared_ptr<const SampleProgram> newProgram)
{
    const SampleProgram* current = published.load();
    if (newProgram.get() == current)
        return;
    if (inUse.load() == current)
    {
        programs.erase (std::remove_if (programs.begin(), programs.end(),
                                        [current] (const std::shared_ptr<const SampleProgram>& old) { return old.get() != current; }),
                        programs.end());
    }

    published.store (newProgram.get());
    if (newProgram != nullptr)
    {
        programs.push_back (std::move (newProgram));
    }
}

juce::StringArray SampledInstrument::listPresets() const
{
    juce::StringArray names;
    for (const SoundLibrary::Entry& entry : SoundLibrary::getEntries())
    {
        names.add (juce::translate (entry.name));
    }
    return names;
}

juce::String SampledInstrument::getPresetGroup (int presetIndex) const
{
    return juce::translate (SoundLibrary::getEntries()[static_cast<size_t> (presetIndex)].group);
}

void SampledInstrument::applyPreset (int presetIndex)
{
    const std::vector<SoundLibrary::Entry>& entries = SoundLibrary::getEntries();
    if (!juce::isPositiveAndBelow (presetIndex, static_cast<int> (entries.size())))
        return;

    const SoundLibrary::Entry& entry = entries[static_cast<size_t> (presetIndex)];
    setProgram (entry.bank, entry.program);
}

double SampledInstrument::getTailLengthSeconds() const
{
    const SampleProgram* sounds = published.load();
    return (sounds != nullptr ? sounds->tailSeconds : 0.0) +
           kLongestRelease * static_cast<double> (juce::jmax (1.0f, parameterValue (releaseIndex))) + kReverbSeconds * 0.5;
}

void SampledInstrument::saveExtraState (juce::ValueTree& extra)
{
    if (keySounds.has_value())
    {
        keySounds->store (extra);
        return;
    }

    extra.setProperty ("bank", bank, nullptr);
    extra.setProperty ("program", program, nullptr);
}

void SampledInstrument::loadExtraState (const juce::ValueTree& extra)
{
    const std::optional<KeySounds> stored = KeySounds::restore (extra);
    if (stored.has_value())
    {
        setKeySounds (*stored);
        return;
    }

    setProgram (static_cast<int> (extra.getProperty ("bank", 0)), static_cast<int> (extra.getProperty ("program", 0)));
}

void SampledInstrument::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    voices = {};
    channelBend = {};
    channelPan = {};
    channelWheel = {};
    channelPedal = {};
    elapsedParts = {};
    continuedKey = -1;
    noteCounter = 0;
    setReverb (parameterValue (reverbIndex));
    reverb.setSampleRate (sampleRate);
    reverb.reset();
    quietSamples = 0;
    if (published.load() == nullptr && keySounds.has_value())
    {
        reload();
    }
    else if (published.load() == nullptr)
    {
        setProgram (bank, program);
    }
}

float SampledInstrument::parameterValue (size_t index) const noexcept { return parameters[index].load(); }

SampledInstrument::Settings SampledInstrument::readSettings() const noexcept
{
    return {parameterValue (gainIndex) * kMasterGain,
            parameterValue (pitchIndex),
            parameterValue (attackIndex) * 0.001f * static_cast<float> (sampleRate),
            parameterValue (releaseIndex),
            parameterValue (toneIndex),
            parameterValue (vibratoIndex),
            parameterValue (velocityIndex),
            parameterValue (reverbIndex)};
}

void SampledInstrument::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const SampleProgram* sounds = published.load();
    if (sounds != inUse.load (std::memory_order_relaxed))
    {
        voices = {};
        inUse.store (sounds);
    }
    if (sounds == nullptr)
        return;

    Settings settings = readSettings();
    settings.gain *= sounds->gain;
    bool hasSound = false;
    const auto render = [&] (int start, int end)
    {
        for (Voice& voice : voices)
        {
            if (voice.region != nullptr)
            {
                hasSound = renderVoice (voice, settings, buffer, start, end - start) || hasSound;
            }
        }
    };

    int position = 0;
    for (const juce::MidiMessageMetadata event : midi)
    {
        const int eventPosition = juce::jlimit (position, buffer.getNumSamples(), event.samplePosition);
        render (position, eventPosition);
        handleMidi (event.getMessage(), *sounds, settings);
        position = eventPosition;
    }
    render (position, buffer.getNumSamples());

    quietSamples = hasSound ? 0 : quietSamples + buffer.getNumSamples();
    if (quietSamples < static_cast<int> (sampleRate * kReverbSeconds))
    {
        addReverb (buffer, settings.reverb);
    }
    else
    {
        quietSamples = static_cast<int> (sampleRate * kReverbSeconds);
    }
}

void SampledInstrument::setReverb (float amount) noexcept
{
    juce::Reverb::Parameters wanted;
    wanted.roomSize = 0.6f;
    wanted.damping = 0.5f;
    wanted.wetLevel = amount * 0.4f;
    wanted.dryLevel = 0.5f;
    wanted.width = 1.0f;
    reverb.setParameters (wanted);
    reverbAmount = amount;
}

void SampledInstrument::addReverb (juce::AudioBuffer<float>& buffer, float amount) noexcept
{
    if (!juce::exactlyEqual (amount, reverbAmount))
    {
        setReverb (amount);
    }
    if (buffer.getNumChannels() > 1)
    {
        reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
    }
    else
    {
        reverb.processMono (buffer.getWritePointer (0), buffer.getNumSamples());
    }
}

void SampledInstrument::handleMidi (const juce::MidiMessage& message, const SampleProgram& sounds, const Settings& settings) noexcept
{
    const int channel = juce::jlimit (1, kNumChannels - 1, message.getChannel());
    const int key = message.isNoteOnOrOff() ? message.getNoteNumber() : 0;
    if (message.isNoteOn() && continuedKey >= 0)
    {
        const int oldKey = std::exchange (continuedKey, -1);
        for (Voice& voice : voices)
        {
            voice.key = voice.held && voice.key == oldKey && voice.channel == channel ? key : voice.key;
        }
        return;
    }
    if (message.isNoteOn())
    {
        startNote (key, channel, message.getVelocity(), sounds, settings);
        return;
    }
    if (message.isPitchWheel())
    {
        const float range = channel == 1 ? kKeyboardBendRange : kMemberBendRange;
        channelBend[static_cast<size_t> (channel)] = static_cast<float> (message.getPitchWheelValue() - 8192) / 8192.0f * range;
        return;
    }
    if (message.isNoteOff())
    {
        for (Voice& voice : voices)
        {
            if (voice.held && voice.key == key && voice.channel == channel)
            {
                voice.held = false;
                voice.pedalled = channelPedal[static_cast<size_t> (channel)];
                if (!voice.pedalled)
                {
                    releaseVoice (voice, settings);
                }
            }
        }
        return;
    }
    if (message.isController())
    {
        handleController (message, settings);
    }
}

void SampledInstrument::handleController (const juce::MidiMessage& message, const Settings& settings) noexcept
{
    const int channel = juce::jlimit (1, kNumChannels - 1, message.getChannel());
    const size_t index = static_cast<size_t> (channel);
    const int value = message.getControllerValue();
    const int elapsedPart = message.getControllerNumber() - kNoteElapsedController;
    if (juce::isPositiveAndBelow (elapsedPart, static_cast<int> (elapsedParts.size())))
    {
        elapsedParts[static_cast<size_t> (elapsedPart)] = value;
    }
    else if (message.isControllerOfType (kNoteContinuesController))
    {
        continuedKey = value;
    }
    else if (message.isControllerOfType (10))
    {
        channelPan[index] = juce::jlimit (-1.0f, 1.0f, static_cast<float> (value - 64) / 63.0f);
    }
    else if (message.isControllerOfType (1))
    {
        channelWheel[index] = static_cast<float> (value) / 127.0f;
    }
    else if (message.isSustainPedalOn() || message.isSustainPedalOff())
    {
        channelPedal[index] = message.isSustainPedalOn();
        for (Voice& voice : voices)
        {
            if (!channelPedal[index] && voice.region != nullptr && voice.pedalled && voice.channel == channel)
            {
                voice.pedalled = false;
                releaseVoice (voice, settings);
            }
        }
    }
    else if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        channelPedal[index] = false;
        for (Voice& voice : voices)
        {
            if (voice.region == nullptr || voice.channel != channel)
                continue;

            voice.held = false;
            voice.pedalled = false;
            releaseVoice (voice, settings, true);
            if (message.isAllSoundOff())
            {
                voice.volume.release (kShortestRelease * static_cast<float> (sampleRate));
            }
        }
    }
}

void SampledInstrument::startNote (int key, int channel, int velocity, const SampleProgram& sounds, const Settings& settings) noexcept
{
    const std::array<int, 3> parts = std::exchange (elapsedParts, {});
    const double elapsed = (parts[0] + (parts[1] << 7) + (parts[2] << 14)) * 0.001 * sampleRate;
    const float strength = static_cast<float> (velocity) / 127.0f;
    const int zone = juce::jlimit (sounds.lowestKey, sounds.highestKey, key);
    ++noteCounter;
    for (const SampleRegion& region : sounds.regions)
    {
        if (zone < region.lowKey || zone > region.highKey || velocity < region.lowVelocity || velocity > region.highVelocity)
            continue;

        for (Voice& other : voices)
        {
            if (region.chokeGroup != 0 && other.region != nullptr && other.region->chokeGroup == region.chokeGroup &&
                other.note != noteCounter)
            {
                other.held = false;
                other.volume.release (kShortestRelease * static_cast<float> (sampleRate));
            }
        }

        Voice& voice = findFreeVoice();
        voice = {};
        voice.region = &region;
        voice.key = key;
        voice.channel = channel;
        voice.held = true;
        voice.loops = region.loop != SampleRegion::Loop::None;
        voice.note = noteCounter;
        voice.velocity = strength * strength;
        voice.position = region.start;
        voice.volume.start (region.volume, key, sampleRate, true);
        voice.modulation.start (region.modulation, key, sampleRate, false);
        voice.bend = channelBend[static_cast<size_t> (channel)];
        voice.pan = channelPan[static_cast<size_t> (channel)];
        if (elapsed > 0.0)
        {
            updateVoice (voice, settings);
            skipAhead (voice, elapsed);
        }
        else
        {
            voice.gains = getGains (voice, settings);
        }
    }
}

SampledInstrument::Voice& SampledInstrument::findFreeVoice() noexcept
{
    Voice* oldest = nullptr;
    Voice* oldestReleased = nullptr;
    for (Voice& voice : voices)
    {
        if (voice.region == nullptr)
            return voice;

        oldest = oldest == nullptr || voice.note < oldest->note ? &voice : oldest;
        const bool isOlder = oldestReleased == nullptr || voice.note < oldestReleased->note;
        oldestReleased = !voice.held && isOlder ? &voice : oldestReleased;
    }
    return oldestReleased != nullptr ? *oldestReleased : *oldest;
}

void SampledInstrument::skipAhead (Voice& voice, double samples) const noexcept
{
    const SampleRegion& region = *voice.region;
    voice.position += voice.increment * samples;
    if (voice.loops && voice.position >= region.loopEnd)
    {
        voice.position = region.loopStart + std::fmod (voice.position - region.loopStart, region.loopEnd - region.loopStart);
    }
    voice.elapsed += samples;
    voice.volume.advance (static_cast<float> (samples));
    voice.modulation.advance (static_cast<float> (samples));
    voice.gains = {};
    voice.gainSteps = {};
    voice.tickLeft = 0;
}

void SampledInstrument::releaseVoice (Voice& voice, const Settings& settings, bool stops) const noexcept
{
    if (voice.region->playsToEnd && !stops)
        return;

    const float shortest = kShortestRelease * static_cast<float> (sampleRate);
    voice.volume.release (juce::jmax (shortest, voice.volume.releaseSamples * settings.releaseFactor));
    voice.modulation.release (voice.modulation.releaseSamples * settings.releaseFactor);
    voice.loops = voice.loops && voice.region->loop != SampleRegion::Loop::WhileHeld;
}

std::array<float, 2> SampledInstrument::getGains (const Voice& voice, const Settings& settings) const noexcept
{
    const SampleRegion& region = *voice.region;
    const float fade =
        voice.elapsed >= static_cast<double> (settings.fadeSamples) ? 1.0f : static_cast<float> (voice.elapsed) / settings.fadeSamples;
    const float strength = 1.0f + (voice.velocity - 1.0f) * settings.velocityAmount;
    const float tremolo = juce::exactlyEqual (region.tremoloToVolume, 0.0f)
                              ? 1.0f
                              : juce::Decibels::decibelsToGain (
                                    region.tremoloToVolume * getWave (voice.elapsed / sampleRate, region.tremoloDelay, region.tremoloRate));
    const float gain = voice.volume.level * strength * region.gain * settings.gain * fade * tremolo;
    return {gain * region.left * juce::jmin (1.0f, 1.0f - voice.pan), gain * region.right * juce::jmin (1.0f, 1.0f + voice.pan)};
}

void SampledInstrument::updateVoice (Voice& voice, const Settings& settings) const noexcept
{
    const SampleRegion& region = *voice.region;
    const size_t channel = static_cast<size_t> (voice.channel);
    if (voice.held)
    {
        voice.bend = channelBend[channel];
        voice.pan = channelPan[channel];
    }

    const double seconds = voice.elapsed / sampleRate;
    const float vibrato = getWave (seconds, region.vibratoDelay, region.vibratoRate);
    const float tremolo = getWave (seconds, region.tremoloDelay, region.tremoloRate);
    const float ownVibrato = juce::jmin (1.0f, settings.vibrato + channelWheel[channel] * kWheelVibrato) * kVibratoDepth;
    const float cents = vibrato * region.vibratoToPitch + tremolo * region.tremoloToPitch +
                        voice.modulation.level * region.modulationToPitch + ownVibrato * getWave (seconds, 0.2f, kVibratoRate);
    const float semitones =
        (static_cast<float> (voice.key) - region.rootKey) * region.keyScale + settings.pitch + voice.bend + cents * 0.01f;
    voice.increment = std::exp2 (static_cast<double> (semitones) / 12.0) * region.sampleRate / sampleRate;

    const float filterCents = voice.modulation.level * region.modulationToFilter + tremolo * region.tremoloToFilter;
    const float frequency = juce::jmin (settings.tone, region.filterFrequency * std::exp2 (filterCents / 1200.0f));
    voice.filters = voice.filters || frequency < kOpenFilter;
    if (voice.filters)
    {
        updateFilter (voice, frequency);
    }

    voice.elapsed += kTickSamples;
    voice.volume.advance (static_cast<float> (kTickSamples));
    voice.modulation.advance (static_cast<float> (kTickSamples));
    const std::array<float, 2> target = getGains (voice, settings);
    for (size_t i = 0; i < target.size(); ++i)
    {
        voice.gainSteps[i] = (target[i] - voice.gains[i]) / static_cast<float> (kTickSamples);
    }
    voice.tickLeft = kTickSamples;
}

void SampledInstrument::updateFilter (Voice& voice, float frequency) const noexcept
{
    const float rate = static_cast<float> (sampleRate);
    const float g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, rate * 0.45f, frequency) / rate);
    const float k = juce::Decibels::decibelsToGain (3.01f - voice.region->filterResonance);
    voice.filterGain = juce::Decibels::decibelsToGain (-voice.region->filterResonance * 0.5f);
    voice.filterA1 = 1.0f / (1.0f + g * (g + k));
    voice.filterA2 = g * voice.filterA1;
    voice.filterA3 = g * voice.filterA2;
}

bool SampledInstrument::renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start,
                                     int numSamples) const noexcept
{
    const SampleRegion& region = *voice.region;
    const juce::AudioBuffer<float>& audio = *region.audio;
    const int length = audio.getNumSamples();
    const int numSources = juce::jmin (2, audio.getNumChannels());
    const int numOutputs = juce::jmin (2, buffer.getNumChannels());
    for (int i = 0; i < numSamples; ++i)
    {
        if (voice.tickLeft == 0)
        {
            if (voice.volume.stage == Envelope::Stage::Off)
            {
                voice = {};
                return true;
            }
            updateVoice (voice, settings);
        }
        if (voice.loops && voice.position >= region.loopEnd)
        {
            voice.position = region.loopStart + std::fmod (voice.position - region.loopStart, region.loopEnd - region.loopStart);
        }
        if (voice.position >= region.end)
        {
            voice = {};
            return true;
        }

        std::array<float, 2> values{};
        for (int source = 0; source < numSources; ++source)
        {
            const size_t index = static_cast<size_t> (source);
            values[index] = readSample (audio.getReadPointer (source), length, voice.position);
            if (voice.filters)
            {
                FilterState& state = voice.filterStates[index];
                const float difference = values[index] - state.second;
                const float first = voice.filterA1 * state.first + voice.filterA2 * difference;
                const float second = state.second + voice.filterA2 * state.first + voice.filterA3 * difference;
                state.first = 2.0f * first - state.first;
                state.second = 2.0f * second - state.second;
                values[index] = second * voice.filterGain;
            }
        }
        values[1] = numSources > 1 ? values[1] : values[0];
        for (int output = 0; output < numOutputs; ++output)
        {
            const size_t index = static_cast<size_t> (output);
            buffer.addSample (output, start + i, values[index] * voice.gains[index]);
            voice.gains[index] += voice.gainSteps[index];
        }
        voice.position += voice.increment;
        --voice.tickLeft;
    }
    return true;
}
} // namespace syntra
