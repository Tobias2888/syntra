#include "engine/TestToneInstrument.h"

namespace syntra
{
namespace
{
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{"gain", 1}, "Gain",
                                                                 juce::NormalisableRange<float> (0.0f, 1.0f), 0.3f));
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{"attack", 1}, "Attack",
                                                                 juce::NormalisableRange<float> (0.1f, 2000.0f, 0.0f, 0.3f), 5.0f,
                                                                 juce::AudioParameterFloatAttributes().withLabel ("ms")));
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{"release", 1}, "Release",
                                                                 juce::NormalisableRange<float> (0.1f, 5000.0f, 0.0f, 0.3f), 150.0f,
                                                                 juce::AudioParameterFloatAttributes().withLabel ("ms")));
        return layout;
    }
} // namespace

TestToneInstrument::TestToneInstrument()
    : BuiltinProcessor (kTypeId, ProcessorKind::Instrument, defaultBuses (ProcessorKind::Instrument), createLayout())
{
    gainParam = apvts.getRawParameterValue ("gain");
    attackParam = apvts.getRawParameterValue ("attack");
    releaseParam = apvts.getRawParameterValue ("release");
}

void TestToneInstrument::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    voices = {};
}

void TestToneInstrument::handleMidi (const juce::MidiMessage& m) noexcept
{
    if (m.isNoteOn())
    {
        Voice* target = nullptr;
        for (auto& v : voices)
            if (v.key < 0)
            {
                target = &v;
                break;
            }
        if (target == nullptr) // steal the quietest voice
        {
            target = &voices[0];
            for (auto& v : voices)
                if (v.level < target->level)
                    target = &v;
        }
        target->key = m.getNoteNumber();
        target->phase = 0.0;
        target->phaseInc = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (target->key) / sampleRate;
        target->level = 0.0f;
        target->velocity = m.getFloatVelocity();
        target->releasing = false;
    }
    else if (m.isNoteOff())
    {
        for (auto& v : voices)
            if (v.key == m.getNoteNumber() && !v.releasing)
                v.releasing = true;
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& v : voices)
            if (v.key >= 0)
                v.releasing = true;
    }
}

void TestToneInstrument::renderVoices (juce::AudioBuffer<float>& buffer, int start, int num) noexcept
{
    const float gain = gainParam->load();
    const float attackStep = 1.0f / (float) juce::jmax (1.0, attackParam->load() * 0.001 * sampleRate);
    const float releaseStep = 1.0f / (float) juce::jmax (1.0, releaseParam->load() * 0.001 * sampleRate);
    const int numChannels = buffer.getNumChannels();

    for (auto& v : voices)
    {
        if (v.key < 0)
            continue;

        for (int i = 0; i < num; ++i)
        {
            if (v.releasing)
            {
                v.level -= releaseStep;
                if (v.level <= 0.0f)
                {
                    v.key = -1;
                    v.level = 0.0f;
                    break;
                }
            }
            else if (v.level < 1.0f)
            {
                v.level = juce::jmin (1.0f, v.level + attackStep);
            }

            const float s = (float) std::sin (v.phase) * v.level * v.velocity * gain;
            v.phase += v.phaseInc;
            if (v.phase >= juce::MathConstants<double>::twoPi)
                v.phase -= juce::MathConstants<double>::twoPi;

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.addSample (ch, start + i, s);
        }
    }
}

void TestToneInstrument::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    int position = 0;
    for (const auto metadata : midi)
    {
        const int eventPos = juce::jlimit (0, buffer.getNumSamples(), metadata.samplePosition);
        if (eventPos > position)
        {
            renderVoices (buffer, position, eventPos - position);
            position = eventPos;
        }
        handleMidi (metadata.getMessage());
    }

    if (position < buffer.getNumSamples())
        renderVoices (buffer, position, buffer.getNumSamples() - position);
}
} // namespace syntra
