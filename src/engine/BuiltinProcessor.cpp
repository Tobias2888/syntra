#include "engine/BuiltinProcessor.h"

namespace syntra
{
juce::String parameterIdOf (const juce::AudioProcessorParameter& p)
{
    if (auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (&p))
        return ranged->getParameterID();
    if (auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (&p))
        return hosted->getParameterID();
    return juce::String (p.getParameterIndex());
}

juce::AudioProcessorParameter* findParameter (const juce::AudioProcessor& processor, const juce::String& id)
{
    for (auto* p : processor.getParameters())
        if (parameterIdOf (*p) == id)
            return p;
    return nullptr;
}

ParamRef::ParamRef (juce::RangedAudioParameter* p)
    : param (p)
    , ranged (p)
    , asFloat (dynamic_cast<juce::AudioParameterFloat*> (p))
    , asChoice (dynamic_cast<juce::AudioParameterChoice*> (p))
    , asBool (dynamic_cast<juce::AudioParameterBool*> (p))
    , asInt (dynamic_cast<juce::AudioParameterInt*> (p))
{
}

ParamRef::ParamRef (juce::AudioProcessorParameter* p) : ParamRef (dynamic_cast<juce::RangedAudioParameter*> (p)) { param = p; }

float ParamRef::load() const noexcept
{
    if (asFloat != nullptr)
        return asFloat->get();
    if (asChoice != nullptr)
        return (float) asChoice->getIndex();
    if (asBool != nullptr)
        return asBool->get() ? 1.0f : 0.0f;
    if (asInt != nullptr)
        return (float) asInt->get();
    if (ranged != nullptr)
        return ranged->convertFrom0to1 (ranged->getValue());
    return param != nullptr ? param->getValue() : 0.0f;
}

ParamRef BuiltinProcessor::paramRef (const juce::String& id) const
{
    auto* p = apvts.getParameter (id);
    jassert (p != nullptr);
    return ParamRef (p);
}

BuiltinProcessor::BuiltinProcessor (juce::String id, ProcessorKind k, const BusesProperties& buses,
                                    juce::AudioProcessorValueTreeState::ParameterLayout layout)
    : juce::AudioProcessor (buses), apvts (*this, nullptr, "PARAMS", std::move (layout)), typeId (std::move (id)), kind (k)
{
}

juce::AudioProcessor::BusesProperties BuiltinProcessor::defaultBuses (ProcessorKind k)
{
    switch (k)
    {
    case ProcessorKind::Instrument:
        return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    case ProcessorKind::Effect:
        return BusesProperties()
            .withInput ("Input", juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    case ProcessorKind::MidiFx:
        return BusesProperties();
    }
    return BusesProperties();
}

const juce::String BuiltinProcessor::getName() const
{
    if (auto* info = findBuiltin (typeId))
        return info->displayName;
    return typeId;
}

bool BuiltinProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    if (kind == ProcessorKind::MidiFx)
        return layout.inputBuses.isEmpty() && layout.outputBuses.isEmpty();

    const auto out = layout.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;

    if (kind == ProcessorKind::Effect)
        return layout.getMainInputChannelSet() == out;

    return true;
}

void BuiltinProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root ("SYNTRA_PROCESSOR");
    root.setProperty ("typeId", typeId, nullptr);
    root.setProperty ("version", 1, nullptr);
    root.appendChild (apvts.copyState(), nullptr);

    juce::ValueTree extra ("EXTRA");
    saveExtraState (extra);
    root.appendChild (extra, nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, dest);
}

void BuiltinProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    auto root = juce::ValueTree::fromXml (*xml);
    if (!root.hasType ("SYNTRA_PROCESSOR"))
        return;

    auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid())
        apvts.replaceState (params);

    loadExtraState (root.getChildWithName ("EXTRA"));
}

juce::String encodeProcessorState (juce::AudioProcessor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    return block.toBase64Encoding();
}

bool restoreProcessorState (juce::AudioProcessor& p, const juce::String& base64)
{
    if (base64.isEmpty())
        return false;
    juce::MemoryBlock block;
    if (!block.fromBase64Encoding (base64))
        return false;
    p.setStateInformation (block.getData(), (int) block.getSize());
    return true;
}

juce::ValueTree readExtraState (const juce::String& base64)
{
    juce::MemoryBlock block;
    if (base64.isEmpty() || !block.fromBase64Encoding (base64))
        return {};
    const auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
    if (xml == nullptr)
        return {};
    const auto root = juce::ValueTree::fromXml (*xml);
    return root.hasType ("SYNTRA_PROCESSOR") ? root.getChildWithName ("EXTRA") : juce::ValueTree();
}
} // namespace syntra
