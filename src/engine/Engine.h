#pragma once
// Internal to Session A. The UI uses EngineFacade only; the CLI, MCP and tests may use Engine directly.

#include "engine/AudioDevices.h"
#include "engine/EngineFacade.h"
#include "engine/Renderer.h"
#include "hosting/PluginManager.h"

#include <map>
#include <optional>
#include <set>

namespace syntra
{
class Engine final : public EngineFacade,
                     private juce::AudioIODeviceCallback,
                     private juce::MidiInputCallback,
                     private juce::ChangeListener,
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
    void setLoopRestart (int64_t) override;
    void setRecordArmed (bool) override;
    void setMetronome (bool) override;
    TransportState getTransportState() const override;
    void previewNote (const juce::String& channelId, int key, float velocity, bool on) override;
    void previewFile (const juce::File&) override;
    void stopPreview() override;
    MeterReading getInsertMeter (int insert) const override;
    float getCpuLoad() const override;
    std::vector<ProcessorLoad> getProcessorLoads() override;
    juce::AudioProcessor* getChannelProcessor (const juce::String& channelId) override;
    juce::AudioProcessor* getSlotProcessor (int insert, int slot) override;
    juce::AudioProcessor* getMidiEffectProcessor (const juce::String& channelId, int index) override;
    juce::AudioDeviceManager& getDeviceManager() override { return deviceManager; }
    PluginManager& getPluginManager() override { return PluginManager::getInstance(); }
    void startMidiLearn (const juce::String& target) override;

    // ---- extras for CLI / tests / MCP
    /** Rebuilds and publishes the render snapshot immediately (message thread). */
    void rebuildNow();
    /** Renders into `buffer` without an audio device. Only valid with openAudioDevice == false. */
    void renderOffline (juce::AudioBuffer<float>& buffer);
    Renderer& getRenderer() noexcept { return renderer; }
    juce::String getDeviceError() const { return deviceError; }
    /** Feeds a message as if it came from a MIDI keyboard (any thread). Controllers that are mapped (or being
        learned) go to their targets instead of the selected channel. */
    void receiveMidi (const juce::MidiMessage&, const juce::String& deviceName = {});
    /** How often the note sequences were compiled (tests: level changes must not recompile them). */
    int getSequenceCompileCount() const noexcept { return sequenceCompiles; }
    /** Applies the controller movements received since the last call (normally done by a timer). Message thread. */
    void consumeControllers();
    bool isLearningMidi() const noexcept { return learning.load(); }
    /** Turns recorded keyboard events into notes now (normally done by a timer). Message thread. */
    void consumeRecordedNotes();

private:
    struct PoolEntry
    {
        juce::String processorType;
        std::shared_ptr<juce::AudioProcessor> processor;
        double preparedRate = 0.0;
        juce::String appliedState; // processorState the processor was last restored from (or found to match)
        std::shared_ptr<ProcessorMeter> meter = std::make_shared<ProcessorMeter>();
        juce::int64 lastBusyTicks = 0, lastSamples = 0; // at the previous getProcessorLoads()
        juce::String failedType;                        // processorType that could not be created (a missing plugin) ...
        int failedListVersion = -1;                     // ... with this plugin list: not tried again until the list changes
    };

    void syncPool();
    void syncEntry (PoolEntry&, const juce::String& processorType, const juce::String& state, double rate);
    std::unique_ptr<RenderSnapshot> buildSnapshot();
    void buildMixer (const Project&, RenderSnapshot&);
    void prepareStretches (const RenderSnapshot& snap);
    bool hasUnmutedClips (const Project& view);
    bool hasUnmutedLists (const Project& view, const ChannelPlayMap& channels);
    void buildAudioClips (const Project&, const std::map<int, int>& insertPos, RenderSnapshot&);
    void changeListenerCallback (juce::ChangeBroadcaster*) override { triggerAsyncUpdate(); }
    void buildAutomations (const Project&, const ChannelPlayMap&, const std::map<int, int>& insertPos, RenderSnapshot&);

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
    static bool isLevelOnlyChange (const juce::ValueTree&, const juce::Identifier& property);
    int sequenceCompiles = 0;
    bool sequencesDirty = true; // the model changed in a way that needs compilePattern/compileSong again
    CompiledSequence cachedPatternSequence, cachedSongSequence;
    ChannelPlayMap cachedPlayMap;

    void handleAsyncUpdate() override { rebuildNow(); }
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m) override
    {
        receiveMidi (m, source != nullptr ? source->getName() : juce::String());
    }

    // MIDI learn and controller mappings (Controllers.cpp)
    struct ControllerEvent
    {
        juce::String device;
        int channel = 1; // 1..16
        int cc = 0;
        int value = 0;
    };
    SpscQueue<ControllerEvent, 1024> controllerEvents; // MIDI threads -> message thread (producers take controllerLock)
    juce::SpinLock controllerLock;
    std::array<std::atomic<bool>, 16 * 128> controllerMapped{}; // [channel0 * 128 + cc]: some mapping uses it
    std::atomic<bool> learning{false};
    juce::String learnTarget; // message thread
    void updateMappedControllers();
    void applyController (const juce::String& target, float normalized);

    struct PendingNote
    {
        juce::int64 tick;
        float velocity;
        juce::String channelId;
    };
    void finishRecordedNote (const PendingNote&, int key, juce::int64 offTick);
    std::map<std::pair<juce::int64, int>, PendingNote> pendingRecorded; // (channel hash, key) -> note-on
    bool takeActive = false;

    struct Replacing
    {
        Renderer::Run run;
        juce::int64 sweptTo = -1;
        juce::int64 playId = 0;
        std::pair<juce::String, juce::String> current;
        std::map<std::pair<juce::String, juce::String>, std::vector<Note>> oldNotes;
    };
    void beginNoteTake (bool alreadyPlaying);
    void rememberOldNotes();
    void continueRecordEdit();
    void replacePassedNotes();
    void replaceNote (Note& note, juce::int64 from, juce::int64 to);
    std::optional<Replacing> replacing;
    juce::int64 playCount = 0;

    juce::ValueTree project;
    juce::UndoManager& undoManager;
    EngineOptions options;

    juce::SharedResourcePointer<AudioSources> audioSources;
    std::set<juce::String> mutedClips;
    std::set<juce::String> mutedLists;
    AudioDevices deviceManager;
    Renderer renderer;
    // ---- recording knob movements into automation (message thread) ----
    struct ParamListener final : juce::AudioProcessorListener
    {
        explicit ParamListener (Engine& e) : engine (e) {}
        void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override;
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
        Engine& engine;
    };
    friend struct ParamListener;
    ParamListener paramListener{*this};
    std::map<const juce::AudioProcessor*, juce::String> processorTargets; // processor -> "channel:<id>" / "insert:<n>/slot:<k>"
    struct RecordingLane
    {
        juce::String automationId, clipId;
        juce::int64 lastTick = -1;
    };
    std::map<juce::String, RecordingLane> recordingLanes; // target -> lane of the current take

public:
    /** True while knob movements are recorded into automation (armed, playing, song mode). */
    bool isRecordingAutomation() const;
    /** Records one value change (normalized 0..1) for a target at the playhead. Message thread. */
    void recordAutomationValue (const juce::String& target, float normalized);

    // ---- audio recording (AudioRecording.cpp) ------------------------------------------------------
    /** Where recorded takes are written (default: Music/SYNTRA/Recordings). */
    void setRecordingFolder (const juce::File& folder)
    {
        recordingFolder = folder;
        findRecordingFolder = nullptr;
    }
    void setRecordingFolder (std::function<juce::File()> findFolder) { findRecordingFolder = std::move (findFolder); }
    juce::File getRecordingFolder() const { return findRecordingFolder != nullptr ? findRecordingFolder() : recordingFolder; }
    /** Renders offline with `input` as the device input (tests). */
    void renderOffline (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>& input);
    /** Prepares a take while recording is armed and inserts are armed; turns a finished take into audio clips.
        Normally called by the engine timer. Message thread. */
    void updateAudioRecording();
    /** Latency between output and input (samples) that recorded takes are shifted by. */
    void setRecordingLatency (int samples) { recordingLatency = samples; }

private:
    void finishAudioTake();
    juce::TimeSliceThread recorderThread{"SYNTRA recorder"};
    std::unique_ptr<AudioRecorder> audioRecorder;
    std::vector<std::pair<int, juce::String>> recorderInserts; // (insert index, inputDevice) the prepared take records
    juce::File recordingFolder =
        juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SYNTRA").getChildFile ("Recordings");
    std::function<juce::File()> findRecordingFolder;
    std::atomic<int> recordingLatency{0};
    int outputLatency = 0; // plugin delay compensation of the last snapshot (message thread)

    std::map<juce::String, PoolEntry> channelPool;     // message thread only
    std::map<std::pair<juce::String, int>, PoolEntry> midiEffectPool;
    std::map<std::pair<int, int>, PoolEntry> slotPool; // (insert index, slot index) -> effect; message thread only
    juce::String deviceError;
    bool metronome = false, recordArmed = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Engine)
};
} // namespace syntra
