#pragma once
// CONTRACT FILE: the only engine API the UI (and MCP UI tools) use (docs/PLAN.md §5.2).
// Everything else goes through the project model. Change only via a `contract` PR.

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace syntra
{
class PluginManager;

enum class PlayMode
{
    Pattern,
    Song
};

struct TransportState
{
    bool playing = false;
    bool recording = false;
    int64_t tick = 0; // the audible position: while playing, behind the sequencer by the plugin delay compensation
    double bpm = 130.0;
    PlayMode mode = PlayMode::Pattern;
    int64_t loopStart = 0;
    int64_t loopEnd = 0; // loopEnd <= loopStart means "no loop region"
    int64_t recordingEnd = -1;
};

struct ProcessorLoad
{
    juce::String target;
    float load = 0.0f;
};

struct MeterReading
{
    float peakL = 0.0f, peakR = 0.0f; // linear, peak since the previous read
    float rmsL = 0.0f, rmsR = 0.0f;   // linear, last block
};

/** Called on the message thread. All methods are safe to call from the message thread only,
    except getTransportState(), getInsertMeter() and getCpuLoad(), which may be called from any thread. */
class EngineFacade
{
public:
    virtual ~EngineFacade() = default;

    // ---- transport
    virtual void play() = 0;
    virtual void stop() = 0;
    virtual void togglePlay() = 0;
    virtual void setPlayMode (PlayMode) = 0;
    virtual void setPositionTicks (int64_t) = 0;
    virtual void setLoop (int64_t start, int64_t end) = 0;
    virtual void setLoopRestart (int64_t) {}
    virtual void setRecordArmed (bool) = 0;
    virtual void setMetronome (bool) = 0;
    virtual TransportState getTransportState() const = 0;

    // ---- live preview (UI keyboard, step clicks, browser)
    virtual void previewNote (const juce::String& channelId, int key, float velocity, bool on) = 0;
    virtual void previewFile (const juce::File&) = 0;
    virtual void stopPreview() = 0;

    // ---- metering
    virtual MeterReading getInsertMeter (int insert) const = 0;
    virtual float getCpuLoad() const = 0;
    /** Share of real time each processor needed recently (0.25 = a quarter of the audio time), averaged since the
        previous call (call it from a UI timer, a few times per second). Targets: "channel:<id>", "insert:<n>/slot:<k>".
        Message thread. */
    virtual std::vector<ProcessorLoad> getProcessorLoads() { return {}; } // 0..1

    // ---- processors (for showing editors). Returned pointers stay valid until the channel/slot
    //      is removed from the model or its processorType changes.
    virtual juce::AudioProcessor* getChannelProcessor (const juce::String& channelId) = 0;
    virtual juce::AudioProcessor* getSlotProcessor (int insert, int slot) = 0;
    virtual juce::AudioProcessor* getMidiEffectProcessor (const juce::String& channelId, int index)
    {
        juce::ignoreUnused (channelId, index);
        return nullptr;
    }

    // ---- devices and plugins
    virtual juce::AudioDeviceManager& getDeviceManager() = 0;
    virtual PluginManager& getPluginManager() = 0;
    /** The next MIDI controller (CC) that arrives is mapped to `target` (§5.1 target grammar): a MAPPING is added to
        CONTROLLER_MAPPINGS (one undo step), which is how the UI learns that it worked. An empty target cancels. */
    virtual void startMidiLearn (const juce::String& target) = 0;
};

struct EngineOptions
{
    bool openAudioDevice = true; // false: no device (tests, CLI, headless MCP)
    double offlineSampleRate = 48000.0;
    int offlineBlockSize = 512;
    bool rendersOffline = false;
};

/** The real engine. The project tree and undo manager must outlive the engine. */
std::unique_ptr<EngineFacade> createEngine (juce::ValueTree project, juce::UndoManager&, EngineOptions = {});

/** A stand-in without audio output, for UI development and UI tests. Transport time advances
    with the wall clock, meters show a moving test signal, processors are created from the registry. */
std::unique_ptr<EngineFacade> createFakeEngine (juce::ValueTree project);
} // namespace syntra
