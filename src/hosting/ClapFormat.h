#pragma once
// CLAP plugin hosting (Session A, M4). JUCE cannot host CLAP, so this is SYNTRA's own juce::AudioPluginFormat.
// Supported: discovery, instruments and effects (main audio ports), notes (CLAP or MIDI dialect), MIDI CCs/pitch bend,
// parameters (incl. automation through ParamRef), state, latency, transport. Not yet: plugin GUIs.

#include <juce_audio_processors/juce_audio_processors.h>

namespace syntra
{
class ClapPluginFormat final : public juce::AudioPluginFormat
{
public:
    juce::String getName() const override { return "CLAP"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String& fileOrIdentifier) override;
    bool fileMightContainThisPluginType (const juce::String& fileOrIdentifier) override;
    juce::String getNameOfPluginFromIdentifier (const juce::String& fileOrIdentifier) override;
    bool pluginNeedsRescanning (const juce::PluginDescription&) override;
    bool doesPluginStillExist (const juce::PluginDescription&) override;
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool recursive, bool allowAsync) override;
    juce::FileSearchPath getDefaultLocationsToSearch() override;
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

    void createPluginInstance (const juce::PluginDescription&, double initialSampleRate, int initialBufferSize,
                               PluginCreationCallback) override;
};
} // namespace syntra
