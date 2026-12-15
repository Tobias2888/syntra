#pragma once
// Internal to Session A. The UI uses EngineFacade only; the CLI, MCP and tests may use Engine directly.

#include "engine/EngineFacade.h"
#include "engine/Renderer.h"
#include "hosting/PluginManager.h"

#include <map>

namespace syntra
{
class Engine final : public EngineFacade,
                     private juce::AudioIODeviceCallback,
                     private juce::ValueTree::Listener,
                     private juce::AsyncUpdater,
                     private juce::Timer
{
public:
    /** Processors are always prepared for (and fed) blocks of at most this many samples. */
    static constexpr int kInternalBlockSize = 512;

    Engine (juce::ValueTree project, juce::UndoManager&, EngineOptions);
    ~Engine() override;

    // ---- EngineFacade
    void play() override;
    void stop() override;
    void togglePlay() override;
    void setPlayMode (PlayMode) override;
    void setPositionTicks (int64_t) override;
    void setLoop (int64_t start, int64_t end) override;
    void setRecordArmed (bool) override;
    void setMetronome (bool) override;
    TransportState getTransportState() const override;
    void previewNote (const juce::String& channelId, int key, float velocity, bool on) override;
    void previewFile (const juce::File&) override;
    void stopPreview() override;
    MeterReading getInsertMeter (int insert) const override;
    float getCpuLoad() const override;
    juce::AudioProcessor* getChannelProcessor (const juce::String& channelId) override;
    juce::AudioProcessor* getSlotProcessor (int insert, int slot) override;
    juce::AudioDeviceManager& getDeviceManager() override { return deviceManager; }
    PluginManager& getPluginManager() override { return pluginManager; }
    void startMidiLearn (const juce::String& target) override;

    // ---- extras for CLI / tests / MCP
    /** Rebuilds and publishes the render snapshot immediately (message thread). */
    void rebuildNow();
    /** Renders into `buffer` without an audio device. Only valid with openAudioDevice == false. */
    void renderOffline (juce::AudioBuffer<float>& buffer);
    Renderer& getRenderer() noexcept { return renderer; }
    juce::String getDeviceError() const { return deviceError; }

private:
    struct PoolEntry
    {
        juce::String processorType;
        std::shared_ptr<juce::AudioProcessor> processor;
        double preparedRate = 0.0;
    };

    void syncPool();
    std::unique_ptr<RenderSnapshot> buildSnapshot();
    static void buildMixer (const Project&, RenderSnapshot&);

    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels, float* const* outputChannelData,
                                           int numOutputChannels, int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

    // ValueTree::Listener
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void modelChanged (const juce::ValueTree& changed);

    void handleAsyncUpdate() override { rebuildNow(); }
    void timerCallback() override { renderer.collectGarbage(); }

    juce::ValueTree project;
    [[maybe_unused]] juce::UndoManager& undoManager; // used by recording / MIDI learn (M2+)
    EngineOptions options;

    juce::AudioDeviceManager deviceManager;
    PluginManager pluginManager;
    Renderer renderer;
    std::map<juce::String, PoolEntry> channelPool; // message thread only
    juce::String deviceError;
    bool metronome = false, recordArmed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};
} // namespace syntra
