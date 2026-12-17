// Audio recording into clips: while recording is armed, every armed mixer insert (except the master) gets a WAV
// file that the audio thread fills while the transport plays in song mode. When the take ends, each file becomes
// an AUDIO_FILE and an audio clip on a free playlist track, played through the insert it was recorded on.
#include "engine/Engine.h"

namespace syntra
{
namespace
{
    int freeTrack (const Project& project, juce::int64 start, juce::int64 end)
    {
        std::set<int> used;
        for (auto& clip : project.getClips())
            if (clip.getStart() < end && clip.getStart() + clip.getLength() > start)
                used.insert (clip.getTrack());
        int track = 0;
        while (used.count (track) > 0)
            ++track;
        return track;
    }

    void deleteFiles (const std::vector<AudioRecorder::Input>& inputs)
    {
        for (auto& input : inputs)
            input.file.deleteFile();
    }
} // namespace

void Engine::renderOffline (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>& input)
{
    jassert (!options.openAudioDevice);
    // the input must cover the whole block; a shorter one is ignored rather than read past its end
    const bool inputFits = input.getNumSamples() >= buffer.getNumSamples();
    jassert (inputFits);
    renderer.process (inputFits ? input.getArrayOfReadPointers() : nullptr, inputFits ? input.getNumChannels() : 0,
                      buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
}

void Engine::updateAudioRecording()
{
    Project view (project);
    std::vector<std::pair<int, juce::String>> armed;
    if (renderer.isRecordArmed())
        for (auto& ins : view.getInserts())
            if (ins.isArmed() && ins.getIndex() != 0)
                armed.push_back ({ins.getIndex(), ins.getInputDevice()});

    if (audioRecorder != nullptr)
    {
        if (audioRecorder->hasStarted())
        {
            const auto t = renderer.getTransportState();
            if (!t.playing || !renderer.isRecordArmed() || t.mode != PlayMode::Song)
                finishAudioTake();
            return;
        }
        if (armed == recorderInserts)
            return;
        // armed inserts changed before anything was recorded: prepare again
        renderer.detachRecorder();
        const auto inputs = audioRecorder->getInputs();
        audioRecorder.reset();
        deleteFiles (inputs);
    }
    else if (armed == recorderInserts)
        return; // nothing armed, or the files could not be created for this set

    recorderInserts = armed;
    if (armed.empty())
        return;

    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    const juce::File folder = getRecordingFolder();
    std::vector<AudioRecorder::Input> inputs;
    for (auto& [index, inputDevice] : armed)
    {
        AudioRecorder::Input input;
        input.insertIndex = index;
        input.channels = InputChannels::parse (inputDevice);
        input.file = folder.getChildFile ("Insert " + juce::String (index) + " " + stamp + ".wav").getNonexistentSibling();
        inputs.push_back (input);
    }
    audioRecorder = std::make_unique<AudioRecorder> (inputs, renderer.getSampleRate(), recorderThread);
    if (!audioRecorder->isValid())
    {
        DBG ("Audio recording: cannot write to " << folder.getFullPathName());
        audioRecorder.reset();
        deleteFiles (inputs);
        return;
    }
    renderer.attachRecorder (audioRecorder.get());
}

void Engine::finishAudioTake()
{
    renderer.detachRecorder();
    const juce::int64 recorded = audioRecorder->getNumSamples();
    const double rate = audioRecorder->getSampleRate();
    const auto start = (juce::int64) std::llround (audioRecorder->getStartTick());
    const auto inputs = audioRecorder->getInputs();
    audioRecorder.reset();   // flushes and closes the files
    recorderInserts.clear(); // the next timer tick prepares a new take if still armed

    // what was played at sample 0 of the take reached the input `latency` samples later
    const int latency = recordingLatency.load() + outputLatency;
    const juce::int64 usable = recorded - latency;
    if (usable <= 0)
    {
        deleteFiles (inputs);
        return;
    }

    Project view (project);
    const double ticksPerSample = view.getBpm() / 60.0 * kPpq / rate;
    const juce::int64 end = renderer.getTransportState().recordingEnd;
    const juce::int64 recordedLength = juce::jmax ((juce::int64) 1, (juce::int64) std::llround ((double) usable * ticksPerSample));
    const juce::int64 length = end > start ? juce::jmin (recordedLength, end - start) : recordedLength;
    undoManager.beginNewTransaction ("Record audio");
    for (auto& input : inputs)
    {
        auto file = view.addAudioFile (input.file.getFullPathName(), &undoManager);
        auto clip = view.addClip ("audio", file.getId(), freeTrack (view, start, start + length), start, length, &undoManager);
        clip.setOffset ((juce::int64) std::llround (latency * ticksPerSample), &undoManager);
        clip.setMixerInsert (input.insertIndex, &undoManager);
    }
    undoManager.beginNewTransaction();
}
} // namespace syntra
