#include "engine/Engine.h"
#include "engine/RecordedNotes.h"

#include "model/Model.h"
#include "model/SheetGrid.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>
#include <set>

namespace syntra
{
Engine::Engine (juce::ValueTree p, juce::UndoManager& um, EngineOptions opts) : project (std::move (p)), undoManager (um), options (opts)
{
    project.addListener (this);
    audioSources->addChangeListener (this);

    if (options.openAudioDevice)
    {
        deviceError = openDefaultAudio (deviceManager);
        if (deviceError.isNotEmpty())
            DBG ("Audio device error: " << deviceError);
        deviceManager.addAudioCallback (this);

        // MIDI keyboards: enable every input unless the user has chosen some (restored device state does that)
        const auto inputs = juce::MidiInput::getAvailableDevices();
        if (std::none_of (inputs.begin(), inputs.end(),
                          [this] (const juce::MidiDeviceInfo& d) { return deviceManager.isMidiInputDeviceEnabled (d.identifier); }))
            for (auto& d : inputs)
                deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
        deviceManager.addMidiInputDeviceCallback ({}, this);
    }
    else
    {
        renderer.setDeviceConfig (options.offlineSampleRate, options.offlineBlockSize);
    }

    recorderThread.startThread();
    rebuildNow();
    startTimerHz (30);
}

Engine::~Engine()
{
    stopTimer();
    if (audioRecorder != nullptr)
    {
        renderer.detachRecorder();
        if (audioRecorder->hasStarted())
            finishAudioTake();
        audioRecorder.reset();
    }
    audioSources->removeChangeListener (this);
    cancelPendingUpdate();
    project.removeListener (this);
    if (options.openAudioDevice)
    {
        deviceManager.removeMidiInputDeviceCallback ({}, this);
        deviceManager.removeAudioCallback (this);
        deviceManager.closeAudioDevice();
    }
}

// ---- transport ---------------------------------------------------------------------------------
void Engine::play()
{
    replacePassedNotes();
    EngineCommand c{EngineCommand::Type::Play};
    c.a = ++playCount;
    renderer.pushCommand (c);
    if (!replacing.has_value())
    {
        beginNoteTake (false);
    }
}

void Engine::stop()
{
    replacePassedNotes();
    replacing.reset();
    renderer.pushCommand ({EngineCommand::Type::Stop});
}

void Engine::togglePlay() { getTransportState().playing ? stop() : play(); }

void Engine::setPlayMode (PlayMode m)
{
    EngineCommand c{EngineCommand::Type::SetMode};
    c.a = m == PlayMode::Pattern ? 0 : 1;
    renderer.pushCommand (c);
}

void Engine::setPositionTicks (int64_t t)
{
    EngineCommand c{EngineCommand::Type::SetPosition};
    c.a = t;
    renderer.pushCommand (c);
}

void Engine::setLoop (int64_t start, int64_t end)
{
    EngineCommand c{EngineCommand::Type::SetLoop};
    c.a = start;
    c.b = end;
    renderer.pushCommand (c);
}

void Engine::setLoopRestart (int64_t t)
{
    EngineCommand c{EngineCommand::Type::SetLoopRestart};
    c.a = t;
    renderer.pushCommand (c);
}

void Engine::setRecordArmed (bool b)
{
    if (recordArmed == b)
        return;

    replacePassedNotes();
    replacing.reset();
    recordArmed = b;
    renderer.setRecordArmed (b);
    if (renderer.getTransportState().playing)
    {
        beginNoteTake (true);
    }
}

void Engine::setMetronome (bool b)
{
    metronome = b;
    renderer.setMetronome (b);
}

// ---- MIDI input and recording --------------------------------------------------------------------
void Engine::receiveMidi (const juce::MidiMessage& m, const juce::String& deviceName)
{
    const auto size = m.getRawDataSize();
    if (size < 1 || size > 3 || m.getRawData()[0] >= 0xf0) // no sysex, clock or active sensing
        return;
    if (m.isController() && m.getControllerNumber() < 120) // 120..127 are channel mode messages
    {
        const int channel = m.getChannel(), cc = m.getControllerNumber();
        if (learning.load() || controllerMapped[(size_t) ((channel - 1) * 128 + cc)].load())
        {
            const juce::SpinLock::ScopedLockType lock (controllerLock);
            controllerEvents.push ({deviceName, channel, cc, m.getControllerValue()});
            return;
        }
    }
    renderer.pushLiveMidi (m.getRawData(), size);
}

void Engine::timerCallback()
{
    renderer.collectGarbage();
    consumeRecordedNotes();
    consumeControllers();
    updateAudioRecording();
    if (!isRecordingAutomation())
        recordingLanes.clear(); // the take ended
}

bool Engine::isRecordingAutomation() const
{
    const auto t = renderer.getTransportState();
    return renderer.isRecordArmed() && t.playing && t.mode == PlayMode::Song;
}

void Engine::ParamListener::audioProcessorParameterChanged (juce::AudioProcessor* processor, int index, float value)
{
    // Only changes made on the message thread (UI, MCP). Automation playback does not notify listeners.
    if (!juce::MessageManager::existsAndIsCurrentThread() || !engine.isRecordingAutomation())
        return;
    auto it = engine.processorTargets.find (processor);
    if (it == engine.processorTargets.end())
        return;
    if (auto* param = processor->getParameters()[index])
        engine.recordAutomationValue (it->second + "/param:" + parameterIdOf (*param), value);
}

void Engine::ParamListener::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details)
{
    // a plugin changed its latency: the delay compensation has to be recomputed (may be called from any thread)
    if (details.latencyChanged)
        engine.triggerAsyncUpdate();
}

void Engine::recordAutomationValue (const juce::String& target, float normalized)
{
    if (!isRecordingAutomation())
        return;
    Project view (project);
    const auto tick = juce::jmax ((juce::int64) 0, (juce::int64) renderer.getTransportState().tick);
    auto& lane = recordingLanes[target];

    Automation automation = view.findAutomation (lane.automationId);
    Clip clip;
    for (auto& c : view.getClips())
        if (c.getId() == lane.clipId)
            clip = c;

    if (!automation.isValid() || !clip.isValid())
    {
        automation = view.addAutomation (target, "Rec " + target.fromLastOccurrenceOf ("/", false, false), &undoManager);
        const int track = juce::jmax (0, (int) view.getTracks().size() - 1);
        clip = view.addClip ("automation", automation.getId(), track, tick, kPpq, &undoManager);
        lane = {automation.getId(), clip.getId(), -1};
    }

    const auto rel = juce::jmax ((juce::int64) 0, tick - clip.getStart());
    constexpr juce::int64 minSpacing = kPpq / 64; // thin out dense knob movements
    auto points = automation.getPoints();
    if (lane.lastTick >= 0 && rel - lane.lastTick < minSpacing && !points.empty())
        points.back().setValue (normalized, &undoManager);
    else
    {
        automation.addPoint (rel, normalized, &undoManager);
        lane.lastTick = rel;
    }
    if (rel + kPpq / 4 > clip.getLength())
        clip.setLength (rel + kPpq / 4, &undoManager);
}

void Engine::consumeRecordedNotes()
{
    replacePassedNotes();
    RecordedEvent e;
    while (renderer.popRecorded (e))
    {
        if (!takeActive)
        {
            takeActive = true;
        }

        const auto type = e.status & 0xf0;
        const auto noteKey = std::make_pair (e.channelHash, (int) e.data1);
        if (type == 0x90 && e.data2 > 0)
        {
            juce::String channelId;
            for (auto& ch : Project (project).getChannels())
                if (ch.getId().hashCode64() == e.channelHash)
                    channelId = ch.getId();
            if (channelId.isNotEmpty())
                pendingRecorded[noteKey] = {e.tick, e.data2 / 127.0f, channelId};
        }
        else
        {
            auto it = pendingRecorded.find (noteKey);
            if (it != pendingRecorded.end())
            {
                finishRecordedNote (it->second, e.data1, e.tick);
                pendingRecorded.erase (it);
            }
        }
    }

    // the take ends when recording stops; notes still held get a short default length
    const TransportState transport = renderer.getTransportState();
    if (takeActive && !(renderer.isRecordArmed() && transport.playing))
    {
        for (auto& [k, pending] : pendingRecorded)
            finishRecordedNote (pending, k.second,
                                transport.recordingEnd > pending.tick ? transport.recordingEnd : pending.tick + kPpq / 4);
        pendingRecorded.clear();
        takeActive = false;
    }
}

void Engine::finishRecordedNote (const PendingNote& on, int key, juce::int64 offTick)
{
    Project view (project);
    auto pattern = view.getCurrentPattern();
    if (!pattern.isValid())
        return;
    const auto length = juce::jmax ((juce::int64) 1, pattern.getLengthTicks());

    continueRecordEdit();
    auto list = pattern.getNoteList (on.channelId, true, &undoManager);
    auto start = ((on.tick % length) + length) % length;
    auto noteLength = offTick - on.tick;
    if (noteLength <= 0)
        noteLength += length; // held across the loop end
    start = quantizeRecorded (start, view.getRecordQuantize(), renderer.getTransportState(), length);
    noteLength = juce::jlimit ((juce::int64) 1, length, noteLength);

    list.addNote (start, noteLength, key, on.velocity, &undoManager);
    keepOnSheet (pattern, list, &undoManager);
}

TransportState Engine::getTransportState() const
{
    auto s = renderer.getTransportState();
    s.tick = renderer.getHeardTick(); // what is audible, behind the sequencer by the plugin delay compensation
    s.recording = s.playing && recordArmed;
    return s;
}

void Engine::previewNote (const juce::String& channelId, int key, float velocity, bool on)
{
    EngineCommand c{on ? EngineCommand::Type::NoteOn : EngineCommand::Type::NoteOff};
    c.channelHash = channelId.hashCode64();
    c.key = key;
    c.velocity = velocity;
    renderer.pushCommand (c);
}

void Engine::previewFile (const juce::File& file)
{
    stopPreview();

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return;

    constexpr double maxSeconds = 60.0;
    const auto numSamples = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * maxSeconds));
    juce::AudioBuffer<float> source ((int) juce::jmin (2u, reader->numChannels), numSamples);
    reader->read (&source, 0, numSamples, 0, true, source.getNumChannels() > 1);

    auto buffer = std::make_unique<PreviewBuffer>();
    buffer->sampleRate = renderer.getSampleRate();
    const double ratio = reader->sampleRate / buffer->sampleRate;
    const int outSamples = (int) std::floor (numSamples / ratio);
    buffer->audio.setSize (2, juce::jmax (1, outSamples));
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* in = source.getReadPointer (juce::jmin (ch, source.getNumChannels() - 1));
        if (std::abs (ratio - 1.0) < 1.0e-9)
        {
            buffer->audio.copyFrom (ch, 0, in, outSamples);
        }
        else
        {
            juce::WindowedSincInterpolator interpolator;
            interpolator.process (ratio, in, buffer->audio.getWritePointer (ch), outSamples, numSamples, 0);
        }
    }
    buffer->audio.applyGain (faderToGain (0.8f)); // unity
    renderer.publishPreview (std::move (buffer));
}

void Engine::stopPreview()
{
    renderer.publishPreview (nullptr);
    renderer.pushCommand ({EngineCommand::Type::StopPreview});
}

MeterReading Engine::getInsertMeter (int insert) const { return renderer.readMeter (insert); }

float Engine::getCpuLoad() const
{
    return options.openAudioDevice ? (float) const_cast<AudioDevices&> (deviceManager).getCpuUsage() : 0.0f;
}

std::vector<ProcessorLoad> Engine::getProcessorLoads()
{
    std::vector<ProcessorLoad> loads;
    const double rate = renderer.getSampleRate();
    auto measure = [&] (PoolEntry& entry, const juce::String& target)
    {
        if (entry.processor == nullptr)
            return;
        const auto busy = entry.meter->busyTicks.load(), samples = entry.meter->samples.load();
        const auto dBusy = busy - entry.lastBusyTicks, dSamples = samples - entry.lastSamples;
        entry.lastBusyTicks = busy;
        entry.lastSamples = samples;
        const double audioSeconds = (double) dSamples / rate;
        const float load = audioSeconds > 0.0 ? (float) (juce::Time::highResolutionTicksToSeconds (dBusy) / audioSeconds) : 0.0f;
        loads.push_back ({target, load});
    };
    for (auto& [id, entry] : channelPool)
        measure (entry, "channel:" + id);
    for (auto& [key, entry] : slotPool)
        measure (entry, "insert:" + juce::String (key.first) + "/slot:" + juce::String (key.second));
    return loads;
}

juce::AudioProcessor* Engine::getChannelProcessor (const juce::String& channelId)
{
    auto it = channelPool.find (channelId);
    if (it == channelPool.end())
    {
        syncPool();
        it = channelPool.find (channelId);
    }
    return it != channelPool.end() ? it->second.processor.get() : nullptr;
}

juce::AudioProcessor* Engine::getMidiEffectProcessor (const juce::String& channelId, int index)
{
    const std::pair<juce::String, int> key (channelId, index);
    std::map<std::pair<juce::String, int>, PoolEntry>::iterator it = midiEffectPool.find (key);
    if (it == midiEffectPool.end())
    {
        syncPool();
        it = midiEffectPool.find (key);
    }
    return it != midiEffectPool.end() ? it->second.processor.get() : nullptr;
}

juce::AudioProcessor* Engine::getSlotProcessor (int insert, int slot)
{
    const auto key = std::make_pair (insert, slot);
    auto it = slotPool.find (key);
    if (it == slotPool.end())
    {
        syncPool();
        it = slotPool.find (key);
    }
    return it != slotPool.end() ? it->second.processor.get() : nullptr;
}

// ---- snapshot building -------------------------------------------------------------------------
void Engine::syncEntry (PoolEntry& entry, const juce::String& processorType, const juce::String& state, double rate)
{
    const int listVersion = PluginManager::getInstance().getPluginListVersion();
    const bool knownToFail = entry.processor == nullptr && entry.failedType == processorType && entry.failedListVersion == listVersion;
    if (!knownToFail && (entry.processor == nullptr || entry.processorType != processorType))
    {
        entry = {};
        entry.processorType = processorType;
        auto created = createProcessorForType (processorType);
        if (created == nullptr)
        {
            // a missing plugin: creating it means scanning in a new process, so do not retry on every edit
            entry.failedType = processorType;
            entry.failedListVersion = PluginManager::getInstance().getPluginListVersion();
        }
        if (created != nullptr)
        {
            restoreProcessorState (*created, state);
            created->setPlayHead (&renderer.getPlayHead());
            created->addListener (&paramListener);
            // release resources before deleting (plugins expect it); deletion happens on the message thread
            entry.processor = std::shared_ptr<juce::AudioProcessor> (created.release(),
                                                                     [] (juce::AudioProcessor* p)
                                                                     {
                                                                         p->releaseResources();
                                                                         delete p;
                                                                     });
            entry.appliedState = state;
        }
    }
    else if (entry.processor != nullptr && state != entry.appliedState)
    {
        // The model's state changed (undo/redo, preset load, file load...). Restore it, unless it is just
        // the processor's own current state written back by storeProcessorStates() before a save/render.
        if (state.isEmpty())
        {
            // no saved state means "defaults": take them from a fresh instance of the same type
            if (auto fresh = createProcessorForType (entry.processorType))
                restoreProcessorState (*entry.processor, encodeProcessorState (*fresh));
        }
        else if (state != encodeProcessorState (*entry.processor))
        {
            restoreProcessorState (*entry.processor, state);
        }
        entry.appliedState = state;
    }

    if (entry.processor != nullptr && entry.preparedRate != rate)
    {
        entry.processor->setNonRealtime (options.rendersOffline);
        entry.processor->setRateAndBufferSizeDetails (rate, kInternalBlockSize);
        entry.processor->prepareToPlay (rate, kInternalBlockSize);
        entry.preparedRate = rate;
    }
}

void Engine::syncPool()
{
    const double rate = renderer.getSampleRate();
    Project view (project);

    juce::StringArray seen;
    std::set<std::pair<juce::String, int>> seenMidiEffects;
    for (auto& ch : view.getChannels())
    {
        int effectIndex = 0;
        for (const MidiEffect& effect : ch.getMidiEffects())
        {
            const std::pair<juce::String, int> key (ch.getId(), effectIndex++);
            seenMidiEffects.insert (key);
            syncEntry (midiEffectPool[key], effect.getProcessorType(), effect.getProcessorState(), rate);
        }
        seen.add (ch.getId());
        syncEntry (channelPool[ch.getId()], ch.getProcessorType(), ch.getProcessorState(), rate);
        if (auto& p = channelPool[ch.getId()].processor)
            processorTargets[p.get()] = "channel:" + ch.getId();
    }
    for (auto it = channelPool.begin(); it != channelPool.end();)
        it = seen.contains (it->first) ? std::next (it) : channelPool.erase (it);

    for (std::map<std::pair<juce::String, int>, PoolEntry>::iterator it = midiEffectPool.begin(); it != midiEffectPool.end();)
    {
        it = seenMidiEffects.count (it->first) > 0 ? std::next (it) : midiEffectPool.erase (it);
    }

    std::set<std::pair<int, int>> seenSlots;
    for (auto& ins : view.getInserts())
        for (auto& slot : ins.getSlots())
        {
            const auto key = std::make_pair (ins.getIndex(), slot.getIndex());
            seenSlots.insert (key);
            syncEntry (slotPool[key], slot.getProcessorType(), slot.getProcessorState(), rate);
            if (auto& p = slotPool[key].processor)
                processorTargets[p.get()] = "insert:" + juce::String (key.first) + "/slot:" + juce::String (key.second);
        }
    for (auto it = slotPool.begin(); it != slotPool.end();)
        it = seenSlots.count (it->first) > 0 ? std::next (it) : slotPool.erase (it);
}

std::unique_ptr<RenderSnapshot> Engine::buildSnapshot()
{
    syncPool();

    Project view (project);
    auto snap = std::make_unique<RenderSnapshot>();
    snap->sampleRate = renderer.getSampleRate();
    snap->maxBlockSize = kInternalBlockSize;
    snap->bpm = view.getBpm();
    snap->mainGain = faderToGain (view.getMasterVolume());
    if (auto live = view.getSelectedChannel(); live.isValid())
        snap->liveChannelHash = live.getId().hashCode64();
    snap->replacesWhileRecording = view.isRecordReplaceMode();
    snap->beatsPerBar = juce::jmax (1, view.getTimeSigNumerator());
    snap->beatTicks = (juce::int64) kPpq * 4 / juce::jmax (1, view.getTimeSigDenominator());
    snap->meter = TimeSignatureMap (view);

    buildMixer (view, *snap);

    std::map<int, int> insertPosForIndex;
    for (size_t pos = 0; pos < snap->inserts.size(); ++pos)
        insertPosForIndex[snap->inserts[pos].index] = (int) pos;

    const auto channels = view.getChannels();
    const bool anySolo = std::any_of (channels.begin(), channels.end(), [] (const Channel& c) { return c.isSolo(); });

    const juce::StringArray soloedInPatterns = view.getSoloedChannelIds();

    ChannelPlayMap playMap;
    snap->channels.reserve (channels.size());
    for (auto& ch : channels)
    {
        auto it = channelPool.find (ch.getId());
        if (it == channelPool.end() || it->second.processor == nullptr)
            continue;

        RenderSnapshot::ChannelRender r;
        r.idHash = ch.getId().hashCode64();
        r.processor = it->second.processor;
        r.meter = it->second.meter;
        const BuiltinProcessor* builtin = dynamic_cast<const BuiltinProcessor*> (r.processor.get());
        r.thirdParty = builtin == nullptr;
        r.startsInsideNotes = builtin != nullptr && builtin->canStartInsideNote();
        const float gain = faderToGain (ch.getVolume());
        const float pan = ch.getPan();
        r.gainL = gain * juce::jmin (1.0f, 1.0f - pan);
        r.gainR = gain * juce::jmin (1.0f, 1.0f + pan);
        r.volume = ch.getVolume();
        r.pan = pan;
        const bool playsInSolo = soloedInPatterns.contains (ch.getId());
        r.muted = (ch.isMuted() && !playsInSolo) || (anySolo && !ch.isSolo());
        auto insertIt = insertPosForIndex.find (ch.getMixerInsert());
        r.insertPos = insertIt != insertPosForIndex.end() ? insertIt->second : 0;
        r.latency = juce::jmax (0, r.processor->getLatencySamples());
        r.scratch.setSize (juce::jmax (2, r.processor->getTotalNumInputChannels(), r.processor->getTotalNumOutputChannels()),
                           kInternalBlockSize);
        r.midi.ensureSize (ch.getMidiEffects().empty() ? 4096 : 40960);
        for (std::map<std::pair<juce::String, int>, PoolEntry>::iterator effect = midiEffectPool.lower_bound ({ch.getId(), 0});
             effect != midiEffectPool.end() && effect->first.first == ch.getId(); ++effect)
        {
            if (effect->second.processor != nullptr)
            {
                r.midiEffects.push_back (effect->second.processor);
                r.startsInsideNotes = false;
            }
        }

        playMap[ch.getId()] = {(int) snap->channels.size(), juce::roundToInt (ch.getPitch()), r.startsInsideNotes, true,
                               ch.isMuted() && playsInSolo};
        snap->channels.push_back (std::move (r));
    }

    // The note sequences only depend on notes, clips, patterns, swing and the channels' layout. Level changes (a fader
    // dragged during playback) reuse the last ones instead of compiling the whole song again.
    const auto sameLayout = [] (const ChannelPlayMap& a, const ChannelPlayMap& b)
    {
        return a.size() == b.size() &&
               std::equal (a.begin(), a.end(), b.begin(),
                           [] (const auto& x, const auto& y)
                           {
                               return x.first == y.first && x.second.index == y.second.index && x.second.transpose == y.second.transpose &&
                                      x.second.playsRecordings == y.second.playsRecordings && x.second.isMuted == y.second.isMuted;
                           });
    };
    if (sequencesDirty || !sameLayout (playMap, cachedPlayMap))
    {
        cachedPatternSequence = compilePattern (view.getCurrentPattern(), playMap, view.getSwing());
        cachedSongSequence = compileSong (view, playMap, view.getSwing());
        holdOverlappingNotes (cachedPatternSequence);
        holdOverlappingNotes (cachedSongSequence);
        cachedPlayMap = playMap;
        sequencesDirty = false;
        ++sequenceCompiles;
    }
    snap->patternSequence = cachedPatternSequence;
    snap->songSequence = cachedSongSequence;
    for (std::pair<const int, std::vector<ClipLevel>>& levels : compileClipLevels (view, playMap))
    {
        snap->channels[(size_t) levels.first].clipLevels = std::move (levels.second);
    }
    buildAutomations (view, playMap, insertPosForIndex, *snap);
    buildAudioClips (view, insertPosForIndex, *snap);
    prepareStretches (*snap);
    computeDelayCompensation (*snap);
    const bool clipsReturn = hasUnmutedClips (view);
    const bool listsReturn = hasUnmutedLists (view, playMap);
    snap->resumesNotes = clipsReturn || listsReturn;
    return snap;
}

void Engine::prepareStretches (const RenderSnapshot& snap)
{
    std::vector<std::vector<NoteStretch>> stretches (snap.channels.size());
    for (const SeqEvent& event : snap.songSequence.events)
    {
        if (!event.isNoteOn() || event.stretch.mode == 0)
            continue;

        std::vector<NoteStretch>& used = stretches[(size_t) event.channel];
        if (std::find (used.begin(), used.end(), event.stretch) == used.end())
        {
            used.push_back (event.stretch);
        }
    }

    for (size_t i = 0; i < snap.channels.size(); ++i)
    {
        if (snap.channels[i].startsInsideNotes)
        {
            static_cast<BuiltinProcessor*> (snap.channels[i].processor.get())
                ->prepareNoteStretches (stretches[i], snap.sampleRate, !options.openAudioDevice);
        }
    }
}

bool Engine::hasUnmutedClips (const Project& view)
{
    std::set<int> mutedTracks;
    for (const Track& track : view.getTracks())
    {
        if (track.isMuted())
        {
            mutedTracks.insert (track.getIndex());
        }
    }

    const std::set<juce::String> before = std::exchange (mutedClips, {});
    bool hasUnmuted = false;
    for (const Clip& clip : view.getClips())
    {
        if (clip.isMuted() || mutedTracks.count (clip.getTrack()) > 0)
        {
            mutedClips.insert (clip.getId());
        }
        else if (before.count (clip.getId()) > 0)
        {
            hasUnmuted = true;
        }
    }
    return hasUnmuted;
}

bool Engine::hasUnmutedLists (const Project& view, const ChannelPlayMap& channels)
{
    const std::set<juce::String> before = std::exchange (mutedLists, {});
    bool hasUnmuted = false;
    for (const Pattern& pattern : view.getPatterns())
    {
        for (const NoteList& list : pattern.getNoteLists())
        {
            const ChannelPlayMap::const_iterator channel = channels.find (list.getChannelId());
            if (channel == channels.end())
                continue;

            const juce::String id = pattern.getId() + "/" + list.getChannelId();
            if (!channel->second.plays (pattern, list))
            {
                mutedLists.insert (id);
            }
            else if (before.count (id) > 0)
            {
                hasUnmuted = true;
            }
        }
    }
    return hasUnmuted;
}

void Engine::buildAudioClips (const Project& view, const std::map<int, int>& insertPos, RenderSnapshot& snap)
{
    const AutomationLane* tempo = nullptr;
    for (const RenderSnapshot::AutomationRender& automation : snap.automations)
    {
        if (automation.kind == RenderSnapshot::AutomationRender::Kind::Tempo)
        {
            tempo = &automation.lane;
        }
    }

    snap.songTime = SongTime::create (snap.bpm, tempo, snap.songSequence.length);
    snap.audioClips = compileAudioClips (view, insertPos, snap.songTime, *audioSources, snap.sampleRate, !options.openAudioDevice);
}

void Engine::buildAutomations (const Project& view, const ChannelPlayMap& channels, const std::map<int, int>& insertPos,
                               RenderSnapshot& snap)
{
    using Kind = RenderSnapshot::AutomationRender::Kind;
    const auto clips = view.getClips();

    auto paramOf = [] (const std::shared_ptr<juce::AudioProcessor>& proc, const juce::String& id)
    { return proc != nullptr ? ParamRef (findParameter (*proc, id)) : ParamRef(); };

    for (auto& automation : view.getAutomations())
    {
        RenderSnapshot::AutomationRender a;
        a.lane = compileAutomation (automation, clips);
        if (a.lane.segments.empty())
            continue;

        const auto t = automation.getTarget();
        bool ok = false;
        if (t == "tempo")
            a.kind = Kind::Tempo, ok = true;
        else if (t == "master/volume")
            a.kind = Kind::MasterVolume, ok = true;
        else if (t.startsWith ("channel:"))
        {
            const auto rest = t.fromFirstOccurrenceOf ("channel:", false, false);
            const auto id = rest.upToFirstOccurrenceOf ("/", false, false);
            const auto what = rest.fromFirstOccurrenceOf ("/", false, false);
            auto it = channels.find (id);
            if (it != channels.end())
            {
                a.index = it->second.index;
                if (what == "volume" || what == "pan")
                    a.kind = what == "volume" ? Kind::ChannelVolume : Kind::ChannelPan, ok = true;
                else if (what.startsWith ("param:"))
                {
                    a.owner = snap.channels[(size_t) a.index].processor;
                    a.param = paramOf (a.owner, what.fromFirstOccurrenceOf ("param:", false, false));
                    a.kind = Kind::Param, ok = (bool) a.param;
                }
            }
        }
        else if (t.startsWith ("insert:"))
        {
            const auto rest = t.fromFirstOccurrenceOf ("insert:", false, false);
            const int index = rest.upToFirstOccurrenceOf ("/", false, false).getIntValue();
            const auto what = rest.fromFirstOccurrenceOf ("/", false, false);
            auto it = insertPos.find (index);
            if (it != insertPos.end())
            {
                a.index = it->second;
                if (what == "volume" || what == "pan")
                    a.kind = what == "volume" ? Kind::InsertVolume : Kind::InsertPan, ok = true;
                else if (what.startsWith ("slot:") && what.contains ("/param:"))
                {
                    auto slot = slotPool.find ({index, what.fromFirstOccurrenceOf ("slot:", false, false).getIntValue()});
                    if (slot != slotPool.end())
                    {
                        a.owner = slot->second.processor;
                        a.param = paramOf (a.owner, what.fromFirstOccurrenceOf ("/param:", false, false));
                        a.kind = Kind::Param, ok = (bool) a.param;
                    }
                }
            }
        }
        if (ok)
            snap.automations.push_back (std::move (a));
    }
}

void applySolo (RenderSnapshot& snap, const std::set<int>& soloed)
{
    // Soloed inserts and everything they feed stay audible. Inserts that feed a soloed insert play only along the way
    // to it (their other sends are dropped). Sidechain sources of audible inserts keep running for the sidechain only.
    // Everything else is muted.
    if (soloed.empty())
        return;
    const int n = (int) snap.inserts.size();
    std::vector<char> down ((size_t) n, 0), up ((size_t) n, 0), side ((size_t) n, 0);
    std::vector<std::vector<int>> feeders ((size_t) n);
    for (int v = 0; v < n; ++v)
        for (auto& [target, gain] : snap.inserts[(size_t) v].sends)
            feeders[(size_t) target].push_back (v);

    std::function<void (int)> goDown = [&] (int v)
    {
        for (auto& [target, gain] : snap.inserts[(size_t) v].sends)
            if (!down[(size_t) target])
            {
                down[(size_t) target] = 1;
                goDown (target);
            }
    };
    std::function<void (int)> goUp = [&] (int v)
    {
        for (int source : feeders[(size_t) v])
            if (!up[(size_t) source])
            {
                up[(size_t) source] = 1;
                goUp (source);
            }
    };
    for (int v : soloed)
    {
        down[(size_t) v] = 1;
        goDown (v);
        goUp (v);
    }
    for (int v = 0; v < n; ++v)
        if (down[(size_t) v])
            for (auto& [source, gain] : snap.inserts[(size_t) v].sidechainSources)
                side[(size_t) source] = 1;

    for (int v = 1; v < n; ++v)
    {
        auto& ins = snap.inserts[(size_t) v];
        if (down[(size_t) v])
            continue;
        if (up[(size_t) v])
        {
            ins.sends.erase (std::remove_if (ins.sends.begin(), ins.sends.end(), [&] (const std::pair<int, float>& s)
                                             { return !up[(size_t) s.first] && soloed.count (s.first) == 0; }),
                             ins.sends.end());
            continue;
        }
        if (side[(size_t) v])
        {
            ins.sends.clear(); // heard only through the sidechain of an audible insert
            continue;
        }
        ins.muted = true;
    }
}

void Engine::buildMixer (const Project& view, RenderSnapshot& snap)
{
    auto inserts = view.getInserts();
    // Position 0 is always the master (model index 0), even if the model has none.
    std::sort (inserts.begin(), inserts.end(), [] (const MixerInsert& a, const MixerInsert& b) { return a.getIndex() < b.getIndex(); });

    auto makeRender = [] (int index, float volume, float pan, bool muted)
    {
        RenderSnapshot::InsertRender r;
        r.index = index;
        const float gain = faderToGain (volume);
        r.gainL = gain * juce::jmin (1.0f, 1.0f - pan);
        r.gainR = gain * juce::jmin (1.0f, 1.0f + pan);
        r.volume = volume;
        r.pan = pan;
        r.muted = muted;
        r.buffer.setSize (2, kInternalBlockSize);
        return r;
    };

    const bool anySolo =
        std::any_of (inserts.begin(), inserts.end(), [] (const MixerInsert& i) { return i.getIndex() != 0 && i.isSolo(); });

    snap.inserts.clear();
    if (inserts.empty() || inserts.front().getIndex() != 0)
        snap.inserts.push_back (makeRender (0, 0.8f, 0.0f, false));

    std::map<int, int> posForIndex;
    std::set<int> soloedPositions; // solo is resolved after the routing is known
    for (auto& ins : inserts)
    {
        const bool isMaster = ins.getIndex() == 0;
        posForIndex[ins.getIndex()] = (int) snap.inserts.size();
        if (!isMaster && anySolo && ins.isSolo())
            soloedPositions.insert ((int) snap.inserts.size());
        auto render = makeRender (ins.getIndex(), ins.getVolume(), ins.getPan(), ins.isMuted());
        if (ins.isArmed() && ins.isMonitoringInput() && !isMaster)
        {
            const auto input = InputChannels::parse (ins.getInputDevice());
            render.inputLeft = input.left;
            render.inputRight = input.right;
        }

        auto slots = ins.getSlots();
        std::sort (slots.begin(), slots.end(), [] (const Slot& a, const Slot& b) { return a.getIndex() < b.getIndex(); });
        for (auto& slot : slots)
        {
            auto it = slotPool.find ({ins.getIndex(), slot.getIndex()});
            if (slot.isBypassed() || it == slotPool.end() || it->second.processor == nullptr)
                continue;
            RenderSnapshot::SlotRender sr;
            sr.processor = it->second.processor;
            sr.meter = it->second.meter;
            sr.thirdParty = dynamic_cast<BuiltinProcessor*> (sr.processor.get()) == nullptr;
            sr.mix = slot.getMix();
            sr.latency = juce::jmax (0, sr.processor->getLatencySamples());
            sr.dry.setSize (2, kInternalBlockSize);
            sr.work.setSize (juce::jmax (2, sr.processor->getTotalNumInputChannels(), sr.processor->getTotalNumOutputChannels()),
                             kInternalBlockSize);
            sr.midi.ensureSize (1024);
            render.slots.push_back (std::move (sr));
        }
        snap.inserts.push_back (std::move (render));
    }
    posForIndex[0] = 0;

    // Routing: explicit ROUTE children (non-sidechain) or, without any, the master.
    // Edges that would create a cycle are dropped (that insert then also feeds the master).
    const int n = (int) snap.inserts.size();
    std::vector<std::vector<std::pair<int, float>>> edges ((size_t) n), sidechainEdges ((size_t) n);
    for (auto& ins : inserts)
    {
        const int from = posForIndex[ins.getIndex()];
        if (from == 0)
            continue;
        for (auto& route : ins.getRoutes())
        {
            auto it = posForIndex.find (route.getTargetInsert());
            if (it == posForIndex.end() || it->second == from)
                continue;
            // sidechain routes only order processing (source before target); the audio goes to the target's
            // sidechain input instead of its mix
            (route.isSidechain() ? sidechainEdges : edges)[(size_t) from].push_back ({it->second, faderToGain (route.getLevel())});
        }
    }

    // Depth-first topological sort; 0 = unvisited, 1 = in progress, 2 = done
    std::vector<int> state ((size_t) n, 0);
    std::vector<int> order;
    std::function<void (int)> visit = [&] (int v)
    {
        state[(size_t) v] = 1;
        for (auto* list : {&edges[(size_t) v], &sidechainEdges[(size_t) v]})
        {
            auto& out = *list;
            for (auto it = out.begin(); it != out.end();)
            {
                if (state[(size_t) it->first] == 1)
                {
                    it = out.erase (it); // back edge -> cycle
                    continue;
                }
                if (state[(size_t) it->first] == 0)
                    visit (it->first);
                ++it;
            }
        }
        state[(size_t) v] = 2;
        order.push_back (v); // post-order: targets before sources
    };
    for (int v = 1; v < n; ++v)
        if (state[(size_t) v] == 0)
            visit (v);

    for (int v = 1; v < n; ++v)
    {
        if (edges[(size_t) v].empty())
            edges[(size_t) v].push_back ({0, 1.0f});
        snap.inserts[(size_t) v].sends = edges[(size_t) v];
        for (auto& [target, gain] : sidechainEdges[(size_t) v])
            snap.inserts[(size_t) target].sidechainSources.push_back ({v, gain});
    }
    applySolo (snap, soloedPositions);
    for (auto& ins : snap.inserts)
    {
        if (!ins.sidechainSources.empty())
            ins.sidechain.setSize (2, kInternalBlockSize);
        ins.sendRamps.assign (ins.sends.size(), -1.0f);
    }

    std::reverse (order.begin(), order.end()); // sources before targets
    order.erase (std::remove (order.begin(), order.end(), 0), order.end());
    order.push_back (0);
    snap.insertOrder = std::move (order);
}

void Engine::rebuildNow()
{
    cancelPendingUpdate();
    updateMappedControllers();
    auto snapshot = buildSnapshot();
    outputLatency = snapshot->outputLatency;
    renderer.publish (std::move (snapshot));
}

void Engine::renderOffline (juce::AudioBuffer<float>& buffer)
{
    jassert (!options.openAudioDevice);
    renderer.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
}

// ---- audio device ------------------------------------------------------------------------------
void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    renderer.setDeviceConfig (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
    recordingLatency = device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
    triggerAsyncUpdate(); // processors get re-prepared on the message thread; output is silent until then
}

void Engine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels, float* const* outputChannelData,
                                               int numOutputChannels, int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    renderer.process (inputChannelData, numInputChannels, outputChannelData, numOutputChannels, numSamples);
}

// ---- model listener ----------------------------------------------------------------------------
void Engine::modelChanged (const juce::ValueTree& changed)
{
    for (auto t = changed; t.isValid(); t = t.getParent())
        if (t.hasType (ids::UI_STATE))
            return; // UI-only data never affects audio
    sequencesDirty = true;
    triggerAsyncUpdate();
}

bool Engine::isLevelOnlyChange (const juce::ValueTree& t, const juce::Identifier& property)
{
    // levels the renderer applies itself; the note sequences do not depend on them
    if (t.hasType (ids::CHANNEL) || t.hasType (ids::INSERT))
        return property == ids::volume || property == ids::pan || property == ids::mute || property == ids::solo;
    return t.hasType (ids::PROJECT) && property == ids::masterVolume;
}

void Engine::valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier& property)
{
    if (isRecordingAutomation())
    {
        // fader/pan/tempo movements -> automation (the model setters are what the UI and MCP call)
        if (t.hasType (ids::CHANNEL) && (property == ids::volume || property == ids::pan))
        {
            const float v = (float) t[property];
            recordAutomationValue ("channel:" + t[ids::id].toString() + "/" + property.toString(),
                                   property == ids::pan ? (v + 1.0f) * 0.5f : v);
        }
        else if (t.hasType (ids::INSERT) && (property == ids::volume || property == ids::pan))
        {
            const float v = (float) t[property];
            recordAutomationValue ("insert:" + t[ids::index].toString() + "/" + property.toString(),
                                   property == ids::pan ? (v + 1.0f) * 0.5f : v);
        }
        else if (t.hasType (ids::PROJECT) && property == ids::masterVolume)
            recordAutomationValue ("master/volume", (float) t[property]);
        else if (t.hasType (ids::PROJECT) && property == ids::bpm)
            recordAutomationValue ("tempo", (float) (((double) t[property] - kAutomationMinBpm) / (kAutomationMaxBpm - kAutomationMinBpm)));
    }
    if (isLevelOnlyChange (t, property))
    {
        triggerAsyncUpdate(); // a new snapshot, but the note sequences stay
        return;
    }
    modelChanged (t);
}
void Engine::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree&) { modelChanged (parent); }
void Engine::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree&, int) { modelChanged (parent); }
void Engine::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) { modelChanged (parent); }

// ---- factory -----------------------------------------------------------------------------------
std::unique_ptr<EngineFacade> createEngine (juce::ValueTree project, juce::UndoManager& um, EngineOptions options)
{
    return std::make_unique<Engine> (std::move (project), um, options);
}
} // namespace syntra
