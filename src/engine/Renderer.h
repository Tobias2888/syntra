#pragma once
// Internal to Session A. The audio-thread side of the engine, independent of any audio device,
// so it can be driven by a device callback, the CLI renderer or tests.

#include "engine/AudioClips.h"
#include "engine/AudioRecorder.h"
#include "engine/BuiltinProcessor.h"
#include "engine/EngineFacade.h"
#include "engine/HeardPosition.h"
#include "engine/Pdc.h"
#include "engine/Sequence.h"
#include "engine/SpscQueue.h"

#include <atomic>
#include <memory>
#include <set>
#include <vector>

namespace syntra
{
/** Time a processor spent in processBlock, counted by the audio thread (lock-free), read by the message thread. */
struct ProcessorMeter
{
    std::atomic<juce::int64> busyTicks{0}; // juce::Time high resolution ticks
    std::atomic<juce::int64> samples{0};   // audio processed in that time

    struct Scope
    {
        Scope (ProcessorMeter* m, int n) noexcept
            : meter (m), numSamples (n), start (m != nullptr ? juce::Time::getHighResolutionTicks() : 0)
        {
        }
        ~Scope()
        {
            if (meter != nullptr)
            {
                meter->busyTicks.fetch_add (juce::Time::getHighResolutionTicks() - start, std::memory_order_relaxed);
                meter->samples.fetch_add (numSamples, std::memory_order_relaxed);
            }
        }
        ProcessorMeter* meter;
        int numSamples;
        juce::int64 start;
    };
};

/** Everything the audio thread needs for one configuration of the project.
    Built on the message thread, immutable while the audio thread uses it (except the scratch
    buffers, which only the audio thread touches), deleted on the message thread. */
struct RenderSnapshot
{
    struct ChannelRender
    {
        juce::int64 idHash = 0;
        std::shared_ptr<juce::AudioProcessor> processor; // keeps the processor alive while in use
        bool thirdParty = false;                         // hosted plugin: not checked by RTSan
        std::shared_ptr<ProcessorMeter> meter;           // CPU time (lives in the processor pool)
        bool startsInsideNotes = false;
        float gainL = 1.0f, gainR = 1.0f;
        bool muted = false;
        float rampL = -1.0f, rampR = -1.0f; // gains applied last (audio thread); < 0 = none yet
        std::vector<ClipLevel> clipLevels;
        float clipLevel = 1.0f;
        juce::int64 clipStart = -1;
        float volume = 0.8f, pan = 0.0f;  // fader and pan (automation recomputes the gains from these)
        int insertPos = 0;                // position in `inserts`
        int latency = 0;                  // reported by the processor (samples)
        PdcDelay pdc;                     // lines the channel up with the slowest path into its insert
        juce::AudioBuffer<float> scratch; // preallocated to maxBlockSize
        juce::MidiBuffer midi;            // preallocated
        std::vector<std::shared_ptr<juce::AudioProcessor>> midiEffects;
    };

    struct SlotRender
    {
        std::shared_ptr<juce::AudioProcessor> processor;
        bool thirdParty = false;               // hosted plugin: not checked by RTSan
        std::shared_ptr<ProcessorMeter> meter; // CPU time (lives in the processor pool)
        float mix = 1.0f;                      // dry/wet
        juce::AudioBuffer<float> dry;          // preallocated (2 x maxBlockSize), used when mix < 1
        juce::AudioBuffer<float> work;         // preallocated (max(in, out) channels x maxBlockSize)
        juce::MidiBuffer midi;                 // effects get an empty MIDI buffer; preallocated
        int latency = 0;                       // reported by the processor (samples)
        PdcDelay dryPdc;                       // delays the dry signal by the slot's latency (used when mix < 1)
    };

    struct InsertRender
    {
        int index = 0;                 // model index (meter id); position 0 is always the master
        std::vector<SlotRender> slots; // in slot order, bypassed slots left out
        float gainL = 1.0f, gainR = 1.0f;
        bool muted = false;
        float rampL = -1.0f, rampR = -1.0f;                  // gains applied last (audio thread); < 0 = none yet
        float volume = 0.8f, pan = 0.0f;                     // fader and pan (automation recomputes the gains from these)
        std::vector<std::pair<int, float>> sends;            // (target position, gain); empty for the master
        std::vector<std::pair<int, float>> sidechainSources; // (source position, gain) feeding the slots' sidechain input
        juce::AudioBuffer<float> sidechain;                  // preallocated when there are sidechain sources
        juce::AudioBuffer<float> buffer;                     // preallocated to maxBlockSize

        // plugin delay compensation
        int latency = 0;                    // sum of the slots' latencies
        int inputLatency = 0;               // latency of the slowest path into this insert
        std::vector<PdcDelay> sendPdc;      // parallel to `sends`
        std::vector<float> sendRamps;       // parallel to `sends`: gain applied last (audio thread), < 0 = none yet
        std::vector<PdcDelay> sidechainPdc; // parallel to `sidechainSources`
        PdcDelay clipPdc;                   // audio clips have no latency: delayed by inputLatency
        juce::AudioBuffer<float> clipInput; // audio clips render here when clipPdc is active; preallocated
        juce::AudioBuffer<float> delayed;   // scratch for delayed sends/sidechain; preallocated when needed

        // armed for recording: the device input is heard through this insert (zero-based device channels, -1 = none)
        int inputLeft = -1, inputRight = -1;
    };

    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    double bpm = 130.0;
    float mainGain = 1.0f; // project main volume, applied after the master insert
    std::vector<ChannelRender> channels;
    std::vector<InsertRender> inserts; // [0] = master
    std::vector<int> insertOrder;      // processing order of positions, sources before targets, master last
    CompiledSequence patternSequence;  // current pattern (pattern mode)
    CompiledSequence songSequence;     // playlist (song mode)
    juce::int64 liveChannelHash = 0;   // channel that live MIDI input plays (selected channel)
    bool replacesWhileRecording = false;
    int outputLatency = 0; // samples between the sequencer and the output (plugin delay compensation)

    struct AutomationRender
    {
        enum class Kind
        {
            ChannelVolume,
            ChannelPan,
            InsertVolume,
            InsertPan,
            MasterVolume,
            Tempo,
            Param
        } kind = Kind::Param;
        int index = -1;                              // channel index or insert position
        ParamRef param;                              // Kind::Param
        std::shared_ptr<juce::AudioProcessor> owner; // keeps the processor alive
        AutomationLane lane;
    };
    std::vector<AutomationRender> automations; // song mode only
    std::vector<AudioClipRender> audioClips;
    SongTime songTime;
    bool resumesNotes = false;
    int beatsPerBar = 4;
    juce::int64 beatTicks = kPpq; // length of one beat (depends on the time signature denominator)
    TimeSignatureMap meter;       // song mode: time signature changes (pattern mode uses beatsPerBar/beatTicks)
    /** The time signature section at a tick: the song's in song mode, the project's own in pattern mode. */
    TimeSignatureMap::Section sectionAt (double tick, bool song) const noexcept
    {
        if (song)
            return meter.sectionAt ((juce::int64) std::floor (tick));
        TimeSignatureMap::Section s;
        s.numerator = beatsPerBar;
        s.denominator = (int) (kPpq * 4 / juce::jmax ((juce::int64) 1, beatTicks));
        return s;
    }
};

/** Plugin delay compensation: reads the latencies already stored in the snapshot (channels, slots) and
    sets up the delays so every path reaches the master at the same time. Message thread, before publishing. */
void computeDelayCompensation (RenderSnapshot& snapshot);

/** Solo with routing (issue #56): the soloed inserts (positions) and everything they feed stay audible; inserts that
    feed a soloed one play only along the way to it; sidechain sources of audible inserts only feed the sidechain;
    all others are muted. Call after the sends and sidechain sources are set, before computeDelayCompensation. */
void applySolo (RenderSnapshot& snapshot, const std::set<int>& soloedPositions);

/** The play head the engine gives every processor: tempo, time signature and position of the transport. */
class EnginePlayHead final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info; // written by the audio thread before each chunk; read by processors on the same thread
};

/** A MIDI message from a keyboard, recorded while the transport plays with recording armed. */
struct RecordedEvent
{
    juce::int64 tick = 0;        // transport position (pattern position in pattern mode)
    juce::int64 channelHash = 0; // channel it was played on
    juce::uint8 status = 0, data1 = 0, data2 = 0;
};

/** Commands sent from the message thread to the audio thread. Plain data, no allocation. */
struct EngineCommand
{
    enum class Type
    {
        NoteOn,
        NoteOff,
        AllNotesOff,
        Play,
        Stop,
        SetPosition,
        SetLoop,
        SetLoopRestart,
        SetMode,
        StopPreview
    };

    Type type = Type::NoteOn;
    juce::int64 channelHash = 0;
    int key = 0;
    float velocity = 0.0f;
    juce::int64 a = 0, b = 0;
};

/** A decoded audio file for previewing (browser), already at the device sample rate. */
struct PreviewBuffer
{
    juce::AudioBuffer<float> audio; // stereo
    double sampleRate = 48000.0;
};

/** Automation is applied every this many samples. */
inline constexpr int kAutomationBlockSize = 32;
inline constexpr int kClipLevelBlockSize = 32;
/** Tempo automation maps 0..1 to this BPM range. */

class Renderer
{
public:
    static constexpr int kMaxInserts = 128;
    static constexpr int kMaxActiveNotes = 1024;
    static constexpr juce::uint64 kNoRun = ~(juce::uint64) 0;

    Renderer();
    ~Renderer();

    // ---- message thread ------------------------------------------------------------------------
    /** Publishes a snapshot. The audio thread picks it up at the start of its next block. */
    void publish (std::unique_ptr<RenderSnapshot>);
    /** Deletes snapshots the audio thread has finished with. Call regularly (timer). */
    void collectGarbage();
    bool pushCommand (const EngineCommand&) noexcept;
    /** Starts playing a preview (replacing any current one). */
    void publishPreview (std::unique_ptr<PreviewBuffer>);
    bool isPreviewPlaying() const noexcept { return previewPlaying.load(); }
    /** Recorded keyboard events, oldest first. Message thread (single consumer). */
    bool popRecorded (RecordedEvent& e) noexcept { return recorded.pop (e); }

    // ---- MIDI input threads (any number of producers) -------------------------------------------
    /** Queues a short MIDI message (1..3 bytes) from a keyboard for the selected channel. */
    void pushLiveMidi (const juce::uint8* data, int size) noexcept;

    /** Give this to every processor (setPlayHead) when it is created. */
    juce::AudioPlayHead& getPlayHead() noexcept { return playHead; }

    // ---- any thread ----------------------------------------------------------------------------
    void setRecordArmed (bool b) noexcept { recordArmed.store (b); }
    bool isRecordArmed() const noexcept { return recordArmed.load(); }
    void setMetronome (bool b) noexcept { metronome.store (b); }

    // ---- device / config (not real-time) -------------------------------------------------------
    void setDeviceConfig (double sampleRate, int maxBlockSize) noexcept;
    double getSampleRate() const noexcept { return deviceSampleRate.load(); }
    int getMaxBlockSize() const noexcept { return deviceMaxBlock.load(); }

    // ---- audio thread --------------------------------------------------------------------------
    /** Renders numSamples into `output` (2 channels). Real-time safe. */
    void process (float* const* output, int numOutputChannels, int numSamples) noexcept SYNTRA_NONBLOCKING;
    /** Same, with device input: armed inserts monitor it and an attached recorder writes it. The input
        pointers may alias the output pointers (some devices do that). */
    void process (const float* const* input, int numInputChannels, float* const* output, int numOutputChannels,
                  int numSamples) noexcept SYNTRA_NONBLOCKING;

    // ---- audio recording (message thread) ----------------------------------------------------------
    /** The recorder gets the input of every block while the transport plays in song mode with recording armed. */
    void attachRecorder (AudioRecorder*) noexcept;
    /** Detaches the recorder and waits until the audio thread no longer uses it (at most one block). */
    void detachRecorder() noexcept;

    // ---- any thread ----------------------------------------------------------------------------
    TransportState getTransportState() const noexcept;

    struct Run
    {
        juce::int64 start = -1;
        juce::int64 position = -1;
    };

    Run getRun() const noexcept;
    /** The position that is audible now: while playing, the sequencer position minus the plugin delay compensation. */
    juce::int64 getHeardTick() const noexcept { return playing.load() ? heardTick.load() : tick.load(); }
    juce::int64 getPlayId() const noexcept { return playId.load(); }
    MeterReading readMeter (int insert) const noexcept;
    bool isOutputActive() const noexcept { return outputActive.load(); }

private:
    void swapInPendingSnapshot() noexcept;
    void processChunk (float* const* output, int numOutputChannels, int offset, int numSamples) noexcept;
    void scheduleSequence (int numSamples) noexcept;
    void storeRun() noexcept;
    void forgetRun() noexcept;
    void releaseSequenceNotes (int sample) noexcept;
    void stopRecordingAt (juce::int64 regionStart, juce::int64 regionEnd) noexcept;
    bool isReplaced (const RenderSnapshot& snapshot, juce::int64 channelHash) const noexcept;
    void addSongPiece (double startTick, int sample, int numSamples) noexcept;
    void renderAudioClips (double ticksPerSample) noexcept;
    void applyClipLevels (RenderSnapshot::ChannelRender& channel, juce::AudioBuffer<float>& audio, bool startsNotes) noexcept;
    void emitEvents (const CompiledSequence&, juce::int64 fromTick, juce::int64 toTick, bool includeTo, double startTick,
                     double ticksPerSample, int sampleBase, int numSamples) noexcept;
    void handleCommand (const EngineCommand&) noexcept;
    void sendAllNotesOff() noexcept;
    void releaseActiveNotes (RenderSnapshot& target) noexcept;
    void updateMeter (int insert, const float* l, const float* r, int numSamples) noexcept;
    void handleLiveMidi() noexcept;
    void carryOverState (RenderSnapshot& from, RenderSnapshot& to) noexcept;
    void sendNoteValue (RenderSnapshot::ChannelRender& channel, const SeqEvent& event, int controller, int value, int sample) noexcept;
    void sendNoteStretch (RenderSnapshot::ChannelRender& channel, const SeqEvent& event, int sample) noexcept;
    void continueAt (RenderSnapshot& snapshot, const SeqEvent& event, int sample = 0) noexcept;
    void startNotesInside (const RenderSnapshot* from, RenderSnapshot& to, bool skipsShortNotes, int sample = 0) noexcept;
    juce::Range<juce::int64> getRegion (const RenderSnapshot& snapshot) const noexcept;
    void resumeNotes (int sample = 0) noexcept;
    const SeqEvent* findReplacement (const RenderSnapshot& from, const RenderSnapshot& to, int oldChannel, int newChannel,
                                     int replaced) const noexcept;
    bool isSequenceNoteDown (juce::int64 channelHash, int key, int midiChannel0, int ignored = -1) const noexcept;
    void releaseChangedNotes (const RenderSnapshot& from, RenderSnapshot& to) noexcept;
    void scheduleClicks (double startTick, double endTick, double ticksPerSample, int sampleBase, int numSamples) noexcept;
    void renderClicks (float* const* output, int numOutputChannels, int offset, int numSamples) noexcept;

    std::atomic<RenderSnapshot*> pending{nullptr};
    RenderSnapshot* current = nullptr; // audio thread only
    SpscQueue<RenderSnapshot*, 64> retired;

    void processBlock (float* const* output, int numOutputChannels, int numSamples) noexcept;
    static constexpr int kMaxInputChannels = 16;
    static constexpr int kInputBlock = 512;
    juce::AudioBuffer<float> inputCopy{kMaxInputChannels, kInputBlock}; // audio thread only
    int numInputs = 0;                                                  // valid channels in inputCopy (audio thread)
    double blockStartTick = 0.0;                                        // transport position at the start of the block
    std::atomic<AudioRecorder*> recorder{nullptr};
    std::atomic<bool> inProcess{false};

    std::atomic<PreviewBuffer*> pendingPreview{nullptr};
    PreviewBuffer* preview = nullptr; // audio thread only
    int previewPos = 0;               // audio thread only
    std::atomic<bool> previewPlaying{false};
    SpscQueue<PreviewBuffer*, 16> retiredPreviews;
    void retirePreview() noexcept;
    void mixPreview (float* const* output, int numOutputChannels, int numSamples) noexcept;
    SpscQueue<EngineCommand, 1024> commands;

    std::atomic<double> deviceSampleRate{48000.0};
    std::atomic<int> deviceMaxBlock{512};

    // transport (written by the audio thread, read anywhere)
    std::atomic<bool> playing{false};
    std::atomic<juce::int64> tick{0};
    std::atomic<juce::int64> heardTick{0};
    HeardPosition heard; // audio thread only
    std::atomic<double> bpm{130.0};
    std::atomic<int> mode{0};
    std::atomic<juce::int64> loopStart{0}, loopEnd{0};
    juce::int64 loopRestart = 0;
    std::atomic<juce::int64> recordingEnd{-1};
    std::atomic<juce::int64> playId{0};
    std::atomic<juce::uint64> run{kNoRun};
    double runStart = -1.0;
    double runEnd = -1.0;
    bool endedInBlock = false;
    std::atomic<bool> outputActive{false};
    double playPos = 0.0;       // ticks, audio thread only
    float lastMainGain = -1.0f; // audio thread only
    EnginePlayHead playHead;
    juce::int64 samplePosition = 0; // audio thread only
    void updatePlayHead() noexcept;
    void processSlots (RenderSnapshot::InsertRender&, int numSamples) noexcept;
    void applyAutomation() noexcept;

    // live MIDI input: producers (MIDI threads) serialise with a spin lock, the audio thread pops lock-free
    struct LiveMidi
    {
        juce::uint8 data[3]{};
        int size = 0;
    };
    SpscQueue<LiveMidi, 1024> liveMidi;
    std::array<std::array<juce::int64, 128>, 16> liveNoteChannel{}; // channel hash each held key started on (audio thread)
    juce::SpinLock liveMidiProducerLock;
    SpscQueue<RecordedEvent, 4096> recorded;
    std::atomic<bool> recordArmed{false}, metronome{false};

    // metronome clicks scheduled for the current chunk (audio thread only)
    struct Click
    {
        int sample;
        bool accent;
    };
    std::array<Click, 16> clicks{};
    int numClicks = 0;

    struct SongPiece
    {
        double startTick = 0.0;
        int sample = 0;
        int numSamples = 0;
        bool jumped = false;
    };
    std::array<SongPiece, 16> songPieces{};
    int numSongPieces = 0;
    double nextPieceTick = -1.0;
    int clickRemaining = 0, clickLength = 0;
    double clickPhase = 0.0, clickInc = 0.0;

    // notes started by the sequencer and not yet released (audio thread only)
    struct ActiveNote
    {
        juce::int64 channelHash;
        juce::uint8 key;
        juce::uint8 midiChannel0; // 0..15
        juce::int64 onTick, length;
        NoteStretch stretch;
    };
    std::array<ActiveNote, kMaxActiveNotes> activeNotes{};
    int numActiveNotes = 0;

    struct MeterAtoms
    {
        std::atomic<float> peakL{0.0f}, peakR{0.0f}, rmsL{0.0f}, rmsR{0.0f};
    };
    mutable std::array<MeterAtoms, kMaxInserts> meters;

    JUCE_DECLARE_NON_COPYABLE (Renderer)
};
} // namespace syntra
