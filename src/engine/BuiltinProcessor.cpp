#include "engine/BuiltinProcessor.h"

namespace syntra
{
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
} // namespace syntra
