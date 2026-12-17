#include "instruments/Sampler.h"

#include "instruments/MovedSounds.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace syntra
{
namespace
{
    constexpr int kRootKey = 60;
    constexpr double kMaximumSeconds = 300.0;
    constexpr float kFastReleaseSeconds = 0.004f;
    constexpr double kMemberBendRange = 48.0;
    constexpr double kKeyboardBendRange = 2.0;

    enum ParameterIndex : size_t
    {
        gainIndex,
        pitchIndex,
        attackIndex,
        decayIndex,
        sustainIndex,
        releaseIndex,
        startIndex,
        endIndex,
        oneShotIndex,
        loopIndex,
        reverseIndex
    };

    constexpr std::array<const char*, 11> kParameterIds{"gain",  "pitch", "attack",  "decay", "sustain", "release",
                                                        "start", "end",   "oneshot", "loop",  "reverse"};

    std::unique_ptr<juce::AudioParameterFloat> createFloat (const char* id, const char* name, juce::NormalisableRange<float> range,
                                                            float initial, const char* unit)
    {
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (id, 1), name, range, initial,
                                                            juce::AudioParameterFloatAttributes().withLabel (unit));
    }

    std::unique_ptr<juce::AudioParameterBool> createBool (const char* id, const char* name, bool initial)
    {
        return std::make_unique<juce::AudioParameterBool> (juce::ParameterID (id, 1), name, initial);
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        const juce::NormalisableRange<float> time (0.0f, 10000.0f, 0.0f, 0.25f);
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        layout.add (createFloat ("gain", "Gain", {0.0f, 2.0f}, 1.0f, ""));
        layout.add (createFloat ("pitch", "Pitch", {-24.0f, 24.0f}, 0.0f, "st"));
        layout.add (createFloat ("attack", "Attack", time, 0.0f, "ms"));
        layout.add (createFloat ("decay", "Decay", time, 0.0f, "ms"));
        layout.add (createFloat ("sustain", "Sustain", {0.0f, 1.0f}, 1.0f, ""));
        layout.add (createFloat ("release", "Release", time, 30.0f, "ms"));
        layout.add (createFloat ("start", "Start", {0.0f, 1.0f}, 0.0f, ""));
        layout.add (createFloat ("end", "End", {0.0f, 1.0f}, 1.0f, ""));
        layout.add (createBool ("oneshot", "One shot", true));
        layout.add (createBool ("loop", "Loop", false));
        layout.add (createBool ("reverse", "Reverse", false));
        return layout;
    }

    float interpolate (const float* data, int length, double position) noexcept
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
} // namespace

Sampler::Sampler() : BuiltinProcessor (kTypeId, ProcessorKind::Instrument, defaultBuses (ProcessorKind::Instrument), createLayout())
{
    for (size_t i = 0; i < parameters.size(); ++i)
    {
        parameters[i] = paramRef (kParameterIds[i]);
    }
}

bool Sampler::loadFile (const juce::File& file)
{
    sampleFile = file;
    if (publishedVariants.load() != nullptr)
    {
        publishVariants ({});
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (file.existsAsFile() ? formats.createReaderFor (file) : nullptr);
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
    {
        publish (nullptr);
        return false;
    }

    const double maximum = reader->sampleRate * kMaximumSeconds;
    const int numSamples = static_cast<int> (juce::jmin (static_cast<double> (reader->lengthInSamples), maximum));
    const int numChannels = juce::jmin (2, static_cast<int> (reader->numChannels));
    std::unique_ptr<Sample> sample = std::make_unique<Sample>();
    sample->sampleRate = reader->sampleRate;
    sample->audio.setSize (numChannels, numSamples);
    reader->read (&sample->audio, 0, numSamples, 0, true, numChannels > 1);
    publish (std::move (sample));
    return true;
}

juce::String Sampler::createState (const juce::File& file, bool oneShot)
{
    Sampler sampler;
    sampler.sampleFile = file;
    sampler.apvts.getParameter (kParameterIds[oneShotIndex])->setValueNotifyingHost (oneShot ? 1.0f : 0.0f);
    return encodeProcessorState (sampler);
}

void Sampler::publish (std::unique_ptr<const Sample> sample)
{
    const Sample* current = published.load();
    if (inUse.load() == current)
    {
        samples.erase (std::remove_if (samples.begin(), samples.end(),
                                       [current] (const std::unique_ptr<const Sample>& old) { return old.get() != current; }),
                       samples.end());
    }

    published.store (sample.get());
    if (sample != nullptr)
    {
        samples.push_back (std::move (sample));
    }
}

void Sampler::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    voices = {};
    channelBend.fill (1.0);
    channelPan = {};
}

void Sampler::saveExtraState (juce::ValueTree& extra) { extra.setProperty ("file", sampleFile.getFullPathName(), nullptr); }

void Sampler::loadExtraState (const juce::ValueTree& extra)
{
    const juce::String path = extra["file"].toString();
    loadFile (juce::File::isAbsolutePath (path) ? findMovedSound (juce::File (path)) : juce::File());
}

float Sampler::parameterValue (size_t index) const noexcept { return parameters[index].load(); }

Sampler::Settings Sampler::readSettings (const Sample& sample) const noexcept
{
    const float samplesPerMs = static_cast<float> (sampleRate * 0.001);
    const double length = sample.audio.getNumSamples();
    const double start = std::floor (static_cast<double> (parameterValue (startIndex)) * (length - 1.0));
    const double end = std::floor (static_cast<double> (parameterValue (endIndex)) * length);
    return {parameterValue (gainIndex),
            1.0f / juce::jmax (1.0f, parameterValue (attackIndex) * samplesPerMs),
            1.0f / juce::jmax (1.0f, parameterValue (decayIndex) * samplesPerMs),
            parameterValue (sustainIndex),
            juce::jmax (1.0f, parameterValue (releaseIndex) * samplesPerMs),
            start,
            juce::jmin (length, juce::jmax (start + 1.0, end)),
            parameterValue (oneShotIndex) > 0.5f,
            parameterValue (loopIndex) > 0.5f,
            parameterValue (reverseIndex) > 0.5f};
}

void Sampler::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const Sample* sample = published.load();
    if (sample != inUse.load (std::memory_order_relaxed))
    {
        voices = {};
        inUse.store (sample);
    }
    if (sample == nullptr)
        return;

    const Settings settings = readSettings (*sample);
    const Variants* variants = publishedVariants.load();
    if (variants != variantsInUse.load (std::memory_order_relaxed))
    {
        variantsInUse.store (variants);
        for (Voice& voice : voices)
        {
            if (voice.stage != Stage::Off)
            {
                chooseAudio (voice, *sample, settings);
            }
        }
    }
    const auto render = [&] (int start, int end)
    {
        for (Voice& voice : voices)
        {
            if (voice.stage != Stage::Off)
            {
                renderVoice (voice, scaleSettings (settings, voice), buffer, start, end - start);
            }
        }
    };

    int position = 0;
    for (const juce::MidiMessageMetadata event : midi)
    {
        const int eventPosition = juce::jlimit (position, buffer.getNumSamples(), event.samplePosition);
        render (position, eventPosition);
        handleMidi (event.getMessage(), *sample, settings);
        position = eventPosition;
    }
    render (position, buffer.getNumSamples());
}

void Sampler::handleMidi (const juce::MidiMessage& message, const Sample& sample, const Settings& settings) noexcept
{
    if (message.isNoteOn() && continuedKey >= 0)
    {
        continueVoice (message.getNoteNumber(), message.getChannel(), sample, settings);
        return;
    }
    if (message.isNoteOn())
    {
        startVoice (message.getNoteNumber(), message.getChannel(), message.getFloatVelocity(), sample, settings);
        return;
    }
    const int elapsedPart = message.isController() ? message.getControllerNumber() - kNoteElapsedController : -1;
    if (juce::isPositiveAndBelow (elapsedPart, static_cast<int> (elapsedParts.size())))
    {
        elapsedParts[static_cast<size_t> (elapsedPart)] = message.getControllerValue();
        return;
    }
    const int speedPart = message.isController() ? message.getControllerNumber() - kNoteSpeedController : -1;
    if (juce::isPositiveAndBelow (speedPart, static_cast<int> (speedParts.size())))
    {
        speedParts[static_cast<size_t> (speedPart)] = message.getControllerValue();
        return;
    }
    if (message.isControllerOfType (kNoteStretchModeController))
    {
        stretchMode = message.getControllerValue();
        return;
    }
    if (message.isControllerOfType (kNoteStretchPitchController))
    {
        stretchPitch = message.getControllerValue() - 64;
        return;
    }
    if (message.isControllerOfType (kNoteContinuesController))
    {
        continuedKey = message.getControllerValue();
        return;
    }
    if (message.isPitchWheel() || message.isControllerOfType (10))
    {
        handleExpression (message);
        return;
    }

    const bool stopAll = message.isAllNotesOff() || message.isAllSoundOff();
    const bool follows = !settings.oneShot || settings.loop;
    for (Voice& voice : voices)
    {
        const bool noteOff = message.isNoteOff() && voice.key == message.getNoteNumber() && voice.channel == message.getChannel();
        voice.held = voice.held && !stopAll && !noteOff;
        if (stopAll || (noteOff && follows))
        {
            releaseVoice (voice, message.isAllSoundOff() ? 0.0f : settings.releaseSamples);
        }
    }
}

void Sampler::handleExpression (const juce::MidiMessage& message) noexcept
{
    const size_t channel = static_cast<size_t> (juce::jlimit (1, kNumChannels - 1, message.getChannel()));
    if (message.isPitchWheel())
    {
        const double range = channel == 1 ? kKeyboardBendRange : kMemberBendRange;
        channelBend[channel] = std::exp2 ((message.getPitchWheelValue() - 8192) / 8192.0 * range / 12.0);
    }
    else
    {
        channelPan[channel] = juce::jlimit (-1.0f, 1.0f, static_cast<float> (message.getControllerValue() - 64) / 63.0f);
    }

    for (Voice& voice : voices)
    {
        if (voice.held && voice.channel == static_cast<int> (channel))
        {
            voice.bend = channelBend[channel];
            voice.pan = channelPan[channel];
        }
    }
}

void Sampler::startVoice (int key, int channel, float velocity, const Sample& sample, const Settings& settings) noexcept
{
    Voice* target = &voices[0];
    for (Voice& voice : voices)
    {
        if (voice.stage == Stage::Off)
        {
            target = &voice;
            break;
        }
        if (voice.age < target->age)
        {
            target = &voice;
        }
    }

    *target = {};
    target->stage = Stage::Attack;
    target->key = key;
    target->channel = channel;
    target->held = true;
    target->bend = channelBend[static_cast<size_t> (channel)];
    target->pan = channelPan[static_cast<size_t> (channel)];
    target->position = settings.reverse ? settings.end - 1.0 : settings.start;
    takeStretch (*target);
    chooseAudio (*target, sample, settings);
    target->velocity = velocity;
    target->age = ++voiceCounter;

    const std::array<int, 3> parts = std::exchange (elapsedParts, {});
    const int elapsedMs = parts[0] + (parts[1] << 7) + (parts[2] << 14);
    if (elapsedMs > 0)
    {
        skipAhead (*target, elapsedMs * 0.001, scaleSettings (settings, *target));
    }
}

void Sampler::takeStretch (Voice& voice) noexcept
{
    const std::array<int, 3> parts = std::exchange (speedParts, {});
    voice.speedCode = parts[0] + (parts[1] << 7) + (parts[2] << 14);
    voice.mode = std::exchange (stretchMode, 0);
    voice.stretchPitch = std::exchange (stretchPitch, 0);
}

void Sampler::chooseAudio (Voice& voice, const Sample& sample, const Settings& settings) const noexcept
{
    const double speed = NoteStretch::getSpeedFromCode (voice.speedCode);
    const double oldScale = voice.scale;
    double semitones = static_cast<double> (static_cast<float> (voice.key - kRootKey) + parameterValue (pitchIndex));
    double increment = speed * sample.sampleRate / sampleRate;
    voice.audio = &sample.audio;
    voice.scale = 1.0;

    const Variants* variants = variantsInUse.load (std::memory_order_relaxed);
    const Variant* match = nullptr;
    for (size_t i = 0; voice.mode > 0 && variants != nullptr && i < variants->size() && match == nullptr; ++i)
    {
        const Variant& variant = (*variants)[i];
        const bool fits =
            variant.speedCode == voice.speedCode && variant.stretch.mode == voice.mode && variant.stretch.pitch == voice.stretchPitch;
        match = fits ? &variant : nullptr;
    }
    if (match != nullptr)
    {
        voice.audio = match->audio.get();
        voice.scale = match->sampleRate / sample.sampleRate / speed;
        increment = match->sampleRate / sampleRate;
    }
    else
    {
        semitones += voice.mode > 0 ? voice.stretchPitch : 0;
    }

    voice.increment = increment * std::exp2 (semitones / 12.0) * (settings.reverse ? -1.0 : 1.0);
    voice.position *= voice.scale / oldScale;
}

Sampler::Settings Sampler::scaleSettings (const Settings& settings, const Voice& voice) noexcept
{
    Settings scaled = settings;
    scaled.start = settings.start * voice.scale;
    scaled.end = juce::jmin (settings.end * voice.scale, static_cast<double> (voice.audio->getNumSamples()));
    return scaled;
}

void Sampler::prepareNoteStretches (const std::vector<NoteStretch>& stretches, double rate, bool waitUntilReady)
{
    const Variants* current = publishedVariants.load();
    if (stretches.empty() && (current == nullptr || current->empty()))
        return;
    if (sources == nullptr)
    {
        sources = std::make_unique<juce::SharedResourcePointer<AudioSources>>();
    }

    Variants next;
    bool hasChanged = false;
    const auto isIn = [] (const Variants& variants, const Variant& wanted, bool onlyRequested)
    {
        return std::any_of (
            variants.begin(), variants.end(), [&wanted, onlyRequested] (const Variant& item)
            { return item.audio == wanted.audio && item.stretch == wanted.stretch && (item.isRequested || !onlyRequested); });
    };
    for (size_t i = 0; published.load() != nullptr && i < stretches.size(); ++i)
    {
        AudioSources::Request request;
        request.file = sampleFile;
        request.sampleRate = rate;
        request.speed = static_cast<double> (stretches[i].speed);
        request.pitch = stretches[i].pitch;
        request.algorithm = stretches[i].getAlgorithm();
        request.owner = juce::String::toHexString (reinterpret_cast<juce::pointer_sized_int> (this)) + "#" + juce::String (i);
        const std::shared_ptr<const AudioSource> audio = (*sources)->get (request, waitUntilReady);
        if (audio == nullptr)
            continue;

        next.push_back ({stretches[i], stretches[i].getSpeedCode(), audio, rate, true});
        hasChanged = hasChanged || current == nullptr || !isIn (*current, next.back(), true);
    }
    for (size_t i = 0; current != nullptr && i < current->size(); ++i)
    {
        Variant old = (*current)[i];
        if (isIn (next, old, false))
            continue;

        hasChanged = true;
        if (std::exchange (old.isRequested, false))
        {
            next.push_back (std::move (old));
        }
    }
    if (hasChanged)
    {
        publishVariants (std::move (next));
    }
}

void Sampler::publishVariants (Variants variants)
{
    const Variants* current = publishedVariants.load();
    if (variantsInUse.load() == current)
    {
        variantSets.erase (std::remove_if (variantSets.begin(), variantSets.end(),
                                           [current] (const std::unique_ptr<const Variants>& old) { return old.get() != current; }),
                           variantSets.end());
    }

    variantSets.push_back (std::make_unique<const Variants> (std::move (variants)));
    publishedVariants.store (variantSets.back().get());
}

void Sampler::continueVoice (int key, int channel, const Sample& sample, const Settings& settings) noexcept
{
    const int oldKey = std::exchange (continuedKey, -1);
    Voice changed;
    takeStretch (changed);
    for (Voice& voice : voices)
    {
        if (voice.stage != Stage::Off && voice.held && voice.key == oldKey && voice.channel == channel)
        {
            voice.key = key;
            voice.speedCode = changed.speedCode;
            voice.mode = changed.mode;
            voice.stretchPitch = changed.stretchPitch;
            chooseAudio (voice, sample, settings);
        }
    }
}

void Sampler::skipAhead (Voice& voice, double seconds, const Settings& settings) const noexcept
{
    const double elapsed = seconds * sampleRate;
    voice.position += voice.increment * voice.bend * elapsed;
    const bool isOutside = voice.position >= settings.end || voice.position < settings.start;
    if (isOutside && !settings.loop)
    {
        voice.stage = Stage::Off;
        return;
    }
    if (isOutside)
    {
        const double region = settings.end - settings.start;
        voice.position = settings.start + std::fmod (std::fmod (voice.position - settings.start, region) + region, region);
    }

    const double attackSamples = 1.0 / settings.attackStep;
    if (elapsed < attackSamples)
    {
        voice.level = static_cast<float> (elapsed) * settings.attackStep;
    }
    else
    {
        const float decayed = static_cast<float> (elapsed - attackSamples) * settings.decayStep;
        voice.stage = decayed >= 1.0f ? Stage::Sustain : Stage::Decay;
        voice.level = 1.0f - juce::jmin (1.0f, decayed) * (1.0f - settings.sustain);
    }
    voice.fade = 0.0f;
    voice.fadeStep = 1.0f / (kFastReleaseSeconds * static_cast<float> (sampleRate));
}

void Sampler::releaseVoice (Voice& voice, float numSamples) const noexcept
{
    if (voice.stage == Stage::Off)
        return;

    const float shortest = kFastReleaseSeconds * static_cast<float> (sampleRate);
    const float step = voice.level / juce::jmax (shortest, numSamples);
    voice.releaseStep = voice.stage == Stage::Release ? juce::jmax (voice.releaseStep, step) : step;
    voice.stage = Stage::Release;
}

float Sampler::advanceEnvelope (Voice& voice, const Settings& settings) const noexcept
{
    switch (voice.stage)
    {
    case Stage::Off:
        return 0.0f;
    case Stage::Attack:
        voice.level += settings.attackStep;
        if (voice.level >= 1.0f)
        {
            voice.level = 1.0f;
            voice.stage = Stage::Decay;
        }
        return voice.level;
    case Stage::Decay:
        voice.level -= settings.decayStep * (1.0f - settings.sustain);
        if (voice.level <= settings.sustain || settings.sustain >= 1.0f)
        {
            voice.level = settings.sustain;
            voice.stage = Stage::Sustain;
        }
        return voice.level;
    case Stage::Sustain:
        return voice.level;
    case Stage::Release:
        voice.level -= voice.releaseStep;
        if (voice.level <= 0.0f)
        {
            voice.level = 0.0f;
            voice.stage = Stage::Off;
        }
        return voice.level;
    }

    return 0.0f;
}

void Sampler::renderVoice (Voice& voice, const Settings& settings, juce::AudioBuffer<float>& buffer, int start, int numSamples) noexcept
{
    const juce::AudioBuffer<float>& audio = *voice.audio;
    const int length = audio.getNumSamples();
    const double region = settings.end - settings.start;
    for (int i = 0; i < numSamples && voice.stage != Stage::Off; ++i)
    {
        if (voice.position >= settings.end || voice.position < settings.start)
        {
            if (!settings.loop)
            {
                voice.stage = Stage::Off;
                return;
            }

            const double offset = std::fmod (voice.position - settings.start, region);
            voice.position = settings.start + (offset < 0.0 ? offset + region : offset);
        }

        voice.fade = juce::jmin (1.0f, voice.fade + voice.fadeStep);
        const float gain = advanceEnvelope (voice, settings) * voice.velocity * settings.gain * voice.fade;
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            const int source = juce::jmin (channel, audio.getNumChannels() - 1);
            const float side = channel == 0 ? -voice.pan : voice.pan;
            const float value = interpolate (audio.getReadPointer (source), length, voice.position);
            buffer.addSample (channel, start + i, value * gain * juce::jmin (1.0f, 1.0f + side));
        }
        voice.position += voice.increment * voice.bend;
    }
}
} // namespace syntra
