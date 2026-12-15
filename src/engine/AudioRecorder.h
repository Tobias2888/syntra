#pragma once
// Internal to Session A. Audio recording: one WAV file per armed mixer insert.

#include "engine/BuiltinProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <memory>
#include <vector>

namespace syntra
{
/** Which device inputs an insert records: "" = 1-2 (stereo), "3" = input 3 (mono), "3-4" = inputs 3 and 4.
    Returns zero-based channels; right < 0 means mono. */
struct InputChannels
{
    int left = 0, right = 1;
    static InputChannels parse (const juce::String& inputDevice);
};

/** One take, prepared while recording is armed. Created and destroyed on the message thread; the audio
    thread only calls write(), which copies into lock-free FIFOs. A background thread polls them and writes the files
    (JUCE's ThreadedWriter signals its thread through a mutex, which the audio thread must not touch). */
class AudioRecorder final : private juce::TimeSliceClient
{
public:
    struct Input
    {
        int insertIndex = 0;
        InputChannels channels;
        juce::File file;
    };

    AudioRecorder (std::vector<Input> inputs, double sampleRate, juce::TimeSliceThread& writerThread);
    /** Flushes and closes the files. */
    ~AudioRecorder() override;

    /** False if a file could not be created. */
    bool isValid() const noexcept { return valid; }

    /** Audio thread: appends this block of device input. The first call marks the start of the take. */
    void write (const float* const* input, int numInputChannels, int numSamples, double tick) noexcept SYNTRA_NONBLOCKING;

    bool hasStarted() const noexcept { return started.load(); }
    double getStartTick() const noexcept { return startTick.load(); }
    juce::int64 getNumSamples() const noexcept { return numSamples.load(); }
    double getSampleRate() const noexcept { return sampleRate; }
    const std::vector<Input>& getInputs() const noexcept { return inputs; }

    /** Samples dropped because the writer thread fell more than the FIFO length behind. */
    juce::int64 getDroppedSamples() const noexcept { return dropped.load(); }

private:
    struct Track
    {
        std::unique_ptr<juce::AudioFormatWriter> writer;
        juce::AudioBuffer<float> ring;
        std::unique_ptr<juce::AbstractFifo> fifo;
    };

    int useTimeSlice() override;
    void drain();

    juce::TimeSliceThread& thread;
    std::vector<Input> inputs;
    std::vector<Track> tracks; // parallel to inputs
    std::vector<float> zeros;  // for inputs the device does not have
    std::atomic<juce::int64> dropped{0};
    double sampleRate;
    bool valid = true;
    std::atomic<bool> started{false};
    std::atomic<double> startTick{0.0};
    std::atomic<juce::int64> numSamples{0};

    JUCE_DECLARE_NON_COPYABLE (AudioRecorder)
};
} // namespace syntra
