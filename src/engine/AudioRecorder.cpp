#include "engine/AudioRecorder.h"

namespace syntra
{
namespace
{
    constexpr int kZeroBlock = 4096;
}

InputChannels InputChannels::parse (const juce::String& inputDevice)
{
    const auto text = inputDevice.trim();
    if (text.isEmpty())
        return {0, 1};
    const int left = juce::jmax (1, text.upToFirstOccurrenceOf ("-", false, false).getIntValue()) - 1;
    if (!text.contains ("-"))
        return {left, -1};
    const int right = juce::jmax (1, text.fromFirstOccurrenceOf ("-", false, false).getIntValue()) - 1;
    return {left, right};
}

AudioRecorder::AudioRecorder (std::vector<Input> inputsToRecord, double rate, juce::TimeSliceThread& writerThread)
    : thread (writerThread), inputs (std::move (inputsToRecord)), zeros ((size_t) kZeroBlock, 0.0f), sampleRate (rate)
{
    juce::WavAudioFormat wav;
    const int fifoSize = (int) rate * 10; // 10 s of buffer
    for (auto& input : inputs)
    {
        Track track;
        const int channels = input.channels.right >= 0 ? 2 : 1;
        input.file.getParentDirectory().createDirectory();
        if (auto stream = input.file.createOutputStream())
        {
            const auto options = juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24);
            std::unique_ptr<juce::OutputStream> out (stream.release());
            track.writer = wav.createWriterFor (out, options);
        }
        valid = valid && track.writer != nullptr;
        track.ring.setSize (channels, fifoSize);
        track.fifo = std::make_unique<juce::AbstractFifo> (fifoSize);
        tracks.push_back (std::move (track));
    }
    thread.addTimeSliceClient (this);
}

AudioRecorder::~AudioRecorder()
{
    thread.removeTimeSliceClient (this); // waits if it is writing right now
    drain();
    tracks.clear(); // closing the writers finishes the WAV headers
}

int AudioRecorder::useTimeSlice()
{
    drain();
    return 20; // ms until the next poll
}

void AudioRecorder::drain()
{
    for (auto& track : tracks)
    {
        const auto scope = track.fifo->read (track.fifo->getNumReady());
        if (track.writer == nullptr)
            continue;
        const int channels = track.ring.getNumChannels();
        auto writeRange = [&] (int start, int size)
        {
            if (size <= 0)
                return;
            const float* data[2] = {track.ring.getReadPointer (0, start), track.ring.getReadPointer (channels - 1, start)};
            track.writer->writeFromFloatArrays (data, channels, size);
        };
        writeRange (scope.startIndex1, scope.blockSize1);
        writeRange (scope.startIndex2, scope.blockSize2);
    }
}

void AudioRecorder::write (const float* const* input, int numInputChannels, int n, double tick) noexcept
{
    if (!started.load())
    {
        startTick.store (tick);
        started.store (true);
    }
    for (int done = 0; done < n;)
    {
        const int block = juce::jmin (n - done, kZeroBlock);
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            auto& track = tracks[i];
            auto channel = [&] (int c) -> const float*
            { return c >= 0 && c < numInputChannels && input[c] != nullptr ? input[c] + done : zeros.data(); };
            const InputChannels& ch = inputs[i].channels;
            const float* data[2] = {channel (ch.left), channel (ch.right >= 0 ? ch.right : ch.left)};
            if (track.fifo->getFreeSpace() < block)
            {
                dropped.store (dropped.load() + block); // the disk is too slow: drop rather than block
                continue;
            }
            const auto scope = track.fifo->write (block);
            for (int c = 0; c < track.ring.getNumChannels(); ++c)
            {
                if (scope.blockSize1 > 0)
                    track.ring.copyFrom (c, scope.startIndex1, data[c], scope.blockSize1);
                if (scope.blockSize2 > 0)
                    track.ring.copyFrom (c, scope.startIndex2, data[c] + scope.blockSize1, scope.blockSize2);
            }
        }
        done += block;
    }
    numSamples.store (numSamples.load() + n);
}
} // namespace syntra
