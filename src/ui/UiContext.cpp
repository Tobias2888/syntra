#include "ui/UiContext.h"

#include "content/InstrumentDownload.h"
#include "instruments/MovedSounds.h"
#include "ui/AudioInputs.h"
#include "ui/ChannelActions.h"
#include "ui/InstrumentSounds.h"

namespace syntra
{
namespace
{
    const juce::Identifier kSelectedChannel ("selectedChannel");
    const juce::Identifier kSelectedInsert ("selectedInsert");
    const juce::Identifier kLoops ("LOOPS");
    const juce::Identifier kStartPoints ("START_POINTS");
    const juce::Identifier kStartPoint ("START_POINT");
    const juce::Identifier kStartTick ("tick");
    constexpr juce::int64 kEndlessTicks = kPpq * 4 * 100000;
    const juce::Identifier kLoop ("LOOP");
    const juce::Identifier kLoopTarget ("target");
    const juce::Identifier kLoopStart ("start");
    const juce::Identifier kLoopEnd ("end");
    constexpr double kSkipSeconds = 5.0;
    constexpr juce::int64 kFewestSkips = 4;
    constexpr juce::uint32 kLoopSettleMs = 500;
    constexpr int kMeterRate = 30;
    constexpr float kMeterDecay = 0.86f;
} // namespace

UiContext::UiContext (Project& p, EngineFacade& e) : project (p), engine (e), recording (p, e), automation (p)
{
    const juce::String previousSelection = project.getUiState()[kSelectedChannel].toString();
    if (!project.getState().hasProperty (ids::selectedChannel) && project.findChannel (previousSelection).isValid())
    {
        project.setSelectedChannel (previousSelection);
    }

    engine.getDeviceManager().addMidiInputDeviceCallback ({}, this);
    InstrumentDownload::getInstance().addChangeListener (this);
    startTimerHz (kMeterRate);
}

UiContext::~UiContext()
{
    InstrumentDownload::getInstance().removeChangeListener (this);
    engine.getDeviceManager().removeMidiInputDeviceCallback ({}, this);
    stopSound();
    stopTimer();
}

void UiContext::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (InstrumentDownload::getInstance().getState() == InstrumentDownload::State::Finished)
    {
        reloadInstruments (*this);
    }
}

juce::UndoManager* UiContext::beginEdit (const juce::String& name)
{
    project.getUndoManager().beginNewTransaction (name);
    return &project.getUndoManager();
}

juce::UndoManager* UiContext::continueEdit() { return &project.getUndoManager(); }

Pattern UiContext::getSelectedPattern() const { return project.getCurrentPattern(); }

Channel UiContext::getSelectedChannel() const { return project.getSelectedChannel(); }

int UiContext::getSelectedInsert() const
{
    const int index = project.getUiState()[kSelectedInsert];
    return project.getInsert (index).isValid() ? index : 0;
}

void UiContext::selectPattern (const juce::String& id)
{
    project.setCurrentPattern (id, nullptr);
    const std::vector<Channel> channels = getPatternChannels (project, project.getCurrentPattern());
    if (!channels.empty() && std::find (channels.begin(), channels.end(), getSelectedChannel()) == channels.end())
    {
        selectChannel (channels.front().getId());
    }
}

void UiContext::selectChannel (const juce::String& id) { project.setSelectedChannel (id); }

void UiContext::setScale (const Scale& scale, juce::UndoManager* undo)
{
    const juce::String channelId = getSelectedChannel().getId();
    scale.storeForChannel (project.getUiState(), channelId, undo);
}

void UiContext::selectInsert (int index) { project.getUiState().setProperty (kSelectedInsert, index, nullptr); }

void UiContext::togglePlay()
{
    if (recording.isCountingIn() || engine.getTransportState().playing)
    {
        stop();
        return;
    }

    start();
}

void UiContext::playFromStart (PlayMode mode)
{
    stop();
    setPlayMode (mode);
    rewind();
    start();
}

void UiContext::togglePause()
{
    if (recording.isCountingIn())
    {
        recording.cancel();
        return;
    }

    const TransportState transport = engine.getTransportState();
    if (!transport.playing)
    {
        start();
        return;
    }
    if (getStartPoint (getPlayMode()) > 0)
    {
        stop();
        return;
    }

    engine.stop();
    engine.setPositionTicks (transport.tick);
}

void UiContext::start()
{
    ++numStarts;
    if (recording.isArmed() && hasArmedInsert (project))
    {
        setPlayMode (PlayMode::Song);
    }
    const PlayMode previous = getPlayMode();
    applySelectedMode();
    sendLoop();
    if (getPlayMode() != previous)
    {
        returnToStart();
    }
    else if (recording.isArmed() && !getLoop (previous).isEmpty() && !getLoop (previous).contains (engine.getTransportState().tick))
    {
        engine.setPositionTicks (getRestartTick (previous));
    }
    recording.start();
}

juce::File UiContext::getRecordingFolder() const
{
    if (findRecordingFolder != nullptr)
        return findRecordingFolder();

    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SYNTRA").getChildFile (kRecordingsFolder);
}

bool UiContext::restart()
{
    if (!recording.isCountingIn() && !engine.getTransportState().playing)
        return false;

    stop();
    engine.setPositionTicks (getRestartTick (getPlayMode()));
    start();
    return true;
}

void UiContext::returnToStart()
{
    const juce::int64 tick = getRestartTick (getPlayMode());
    if (tick > 0)
    {
        engine.setPositionTicks (tick);
    }
}

juce::int64 UiContext::getRestartTick (PlayMode mode) const
{
    const juce::Range<juce::int64> loop = getLoop (mode);
    const juce::int64 point = getStartPoint (mode);
    return point > 0 && (loop.isEmpty() || loop.contains (point)) ? point : loop.getStart();
}

juce::int64 UiContext::getStartPoint (PlayMode mode) const
{
    const juce::ValueTree points = project.getUiState().getChildWithName (kStartPoints);
    const juce::int64 tick = points.getChildWithProperty (kLoopTarget, getLoopTarget (mode))[kStartTick];
    const bool isOutside = mode == PlayMode::Pattern && tick >= getSelectedPattern().getLengthTicks();
    return tick <= 0 || isOutside ? 0 : tick;
}

void UiContext::setStartPoint (PlayMode mode, juce::int64 tick)
{
    const juce::String target = getLoopTarget (mode);
    juce::ValueTree points = project.getUiState().getOrCreateChildWithName (kStartPoints, nullptr);
    juce::ValueTree entry = points.getChildWithProperty (kLoopTarget, target);
    if (tick <= 0 || target.isEmpty())
    {
        points.removeChild (entry, nullptr);
    }
    else if (entry.isValid())
    {
        entry.setProperty (kStartTick, tick, nullptr);
    }
    else
    {
        points.appendChild ({kStartPoint, {{kLoopTarget, target}, {kStartTick, tick}}}, nullptr);
    }
    sendLoopRestart();
}

void UiContext::rewind()
{
    const TransportState transport = engine.getTransportState();
    const bool isAtPoint = !transport.playing && !recording.isCountingIn() && transport.tick == getRestartTick (getPlayMode());
    stop();
    engine.setPositionTicks (isAtPoint ? getLoop (getPlayMode()).getStart() : getRestartTick (getPlayMode()));
}

juce::int64 UiContext::skip (int direction)
{
    const TransportState transport = engine.getTransportState();
    if (recording.isCountingIn() || (recording.isArmed() && transport.playing))
        return transport.tick;

    const PlayMode mode = getPlayMode();
    const juce::int64 jump = std::llround (kSkipSeconds * transport.bpm / 60.0 * kPpq);
    const juce::Range<juce::int64> range = getPlayingRange (mode);
    if (range.isEmpty())
    {
        juce::int64 end = transport.tick;
        for (const Clip& clip : project.getClips())
        {
            end = juce::jmax (end, clip.getStart() + clip.getLength());
        }
        const juce::int64 target = juce::jlimit (static_cast<juce::int64> (0), end, transport.tick + direction * jump);
        engine.setPositionTicks (target);
        return target;
    }

    const std::array<juce::int64, 3> steps{jump, getBarTicks(), getBeatTicks()};
    const auto fits = [&range] (juce::int64 step) { return step * kFewestSkips <= range.getLength(); };
    const std::array<juce::int64, 3>::const_iterator fitting = std::find_if (steps.begin(), steps.end(), fits);
    const juce::int64 step = fitting != steps.end() ? *fitting : steps.back();
    const juce::int64 tick = mode == PlayMode::Pattern ? transport.tick % getSelectedPattern().getLengthTicks() : transport.tick;
    const juce::int64 reached = juce::jmax (range.getStart(), tick + direction * step);
    const juce::int64 target = reached >= range.getEnd() ? range.getStart() : reached;
    engine.setPositionTicks (target);
    return target;
}

void UiContext::toggleRecording()
{
    recording.setArmed (!recording.isArmed());
    sendLoop();
    if (recording.isArmed())
    {
        checkMicrophone (*this);
    }
    if (recording.isArmed() && recording.getOptions().startsPlaying && !engine.getTransportState().playing)
    {
        start();
    }
}

void UiContext::stop()
{
    recording.cancel();
    engine.stop();
    applySelectedMode();
    returnToStart();
}

void UiContext::setPlayMode (PlayMode mode)
{
    selectedMode.reset();
    changePlayMode (mode);
}

void UiContext::changePlayMode (PlayMode mode)
{
    if (getPlayMode() == mode)
        return;

    requestedMode = mode;
    engine.setPlayMode (mode);
    sendLoop();
}

PlayMode UiContext::getPlayMode() const { return requestedMode.value_or (engine.getTransportState().mode); }

juce::String UiContext::getLoopTarget (PlayMode mode) const
{
    return mode == PlayMode::Song ? juce::String ("song") : getSelectedPattern().getId();
}

juce::Range<juce::int64> UiContext::getLoop (PlayMode mode) const
{
    const juce::ValueTree loops = project.getUiState().getChildWithName (kLoops);
    const juce::ValueTree loop = loops.getChildWithProperty (kLoopTarget, getLoopTarget (mode));
    const juce::int64 start = loop[kLoopStart];
    const juce::int64 end = loop[kLoopEnd];
    const juce::int64 limit = mode == PlayMode::Pattern ? getSelectedPattern().getLengthTicks() : end;
    if (!loop.isValid() || start < 0 || juce::jmin (end, limit) <= start)
        return {};

    return {start, juce::jmin (end, limit)};
}

juce::Range<juce::int64> UiContext::getPlayingRange (PlayMode mode) const
{
    const juce::Range<juce::int64> loop = getLoop (mode);
    if (!loop.isEmpty() || mode == PlayMode::Song)
        return loop;

    return {0, getSelectedPattern().getLengthTicks()};
}

void UiContext::setLoop (PlayMode mode, juce::Range<juce::int64> loop)
{
    const juce::String target = getLoopTarget (mode);
    if (target.isEmpty())
        return;

    juce::ValueTree loops = project.getUiState().getOrCreateChildWithName (kLoops, nullptr);
    juce::ValueTree entry = loops.getChildWithProperty (kLoopTarget, target);
    if (loop.isEmpty())
    {
        loops.removeChild (entry, nullptr);
    }
    else if (entry.isValid())
    {
        entry.setProperty (kLoopStart, loop.getStart(), nullptr);
        entry.setProperty (kLoopEnd, loop.getEnd(), nullptr);
    }
    else
    {
        loops.appendChild ({kLoop, {{kLoopTarget, target}, {kLoopStart, loop.getStart()}, {kLoopEnd, loop.getEnd()}}}, nullptr);
    }
    sendLoop();
}

void UiContext::moveToLoopStart (PlayMode mode)
{
    const juce::Range<juce::int64> loop = getLoop (mode);
    if (!loop.isEmpty() && getPlayMode() == mode && !engine.getTransportState().playing)
    {
        engine.setPositionTicks (loop.getStart());
    }
}

void UiContext::sendLoopRestart()
{
    const juce::int64 restart = loopsFromStartPoint && !recording.isArmed() ? getStartPoint (getPlayMode()) : 0;
    if (restart == sentLoopRestart)
        return;

    sentLoopRestart = restart;
    engine.setLoopRestart (restart);
}

void UiContext::sendLoop()
{
    sendLoopRestart();
    const juce::Range<juce::int64> endless (0, kEndlessTicks);
    const juce::Range<juce::int64> section = getLoop (getPlayMode());
    const juce::Range<juce::int64> loop = recording.isArmed() && section.isEmpty() ? endless : section;
    if (loop == sentLoop)
        return;

    sentLoop = loop;
    loopSentAt = juce::Time::getMillisecondCounter();
    engine.setLoop (loop.getStart(), loop.getEnd());
}

void UiContext::adoptEngineLoop()
{
    const TransportState transport = engine.getTransportState();
    const bool hasLoop = transport.loopEnd > transport.loopStart;
    const juce::Range<juce::int64> loop =
        hasLoop ? juce::Range<juce::int64> (transport.loopStart, transport.loopEnd) : juce::Range<juce::int64>();
    const bool changed = std::exchange (seenLoop, loop) != loop;
    if (!changed || loop == sentLoop || juce::Time::getMillisecondCounter() - loopSentAt < kLoopSettleMs)
        return;

    sentLoop = loop;
    setLoop (getPlayMode(), loop);
}

void UiContext::panelSelected (PanelId id)
{
    const bool isPatternPanel = id == PanelId::ChannelRack || id == PanelId::PianoRoll;
    if (!playsSelectedPanel || (!isPatternPanel && id != PanelId::Playlist))
        return;

    selectedMode = isPatternPanel ? PlayMode::Pattern : PlayMode::Song;
    if (!engine.getTransportState().playing)
    {
        applySelectedMode();
    }
}

void UiContext::applySelectedMode()
{
    if (playsSelectedPanel && selectedMode.has_value())
    {
        changePlayMode (*selectedMode);
    }
    selectedMode.reset();
}

void UiContext::playNote (const juce::String& channelId, int key, float velocity, bool isDown)
{
    engine.previewNote (channelId, key, velocity, isDown);
    markNote (channelId, key, isDown);
}

void UiContext::playSound (const juce::File& file)
{
    stopSound();
    soundStarted = juce::Time::getCurrentTime();
    juce::Desktop::getInstance().addGlobalMouseListener (this);
    engine.previewFile (file);
}

void UiContext::playRendered (std::function<void (const juce::File&)> render)
{
    stopSound();
    const int request = ++*soundRequest;
    const std::weak_ptr<std::atomic<int>> newest = soundRequest;
    renderThread->pool.addJob (
        [this, request, newest, render = std::move (render)]() mutable
        {
            const std::shared_ptr<juce::TemporaryFile> file = std::make_shared<juce::TemporaryFile> (".wav");
            const std::shared_ptr<std::atomic<int>> before = newest.lock();
            if (before != nullptr && before->load() == request)
            {
                render (file->getFile());
            }

            juce::MessageManager::callAsync (
                [this, request, newest, file, used = std::move (render)]
                {
                    const std::shared_ptr<std::atomic<int>> current = newest.lock();
                    if (current != nullptr && current->load() == request && file->getFile().existsAsFile())
                    {
                        playSound (file->getFile());
                    }
                });
        });
}

void UiContext::stopSound()
{
    ++*soundRequest;
    if (!soundStarted.has_value())
        return;

    soundStarted.reset();
    juce::Desktop::getInstance().removeGlobalMouseListener (this);
    engine.stopPreview();
}

void UiContext::mouseDown (const juce::MouseEvent& event)
{
    if (soundStarted.has_value() && event.eventTime > *soundStarted)
    {
        stopSound();
    }
}

void UiContext::performNote (const juce::String& channelId, int key, float velocity, bool isDown)
{
    playNote (channelId, key, velocity, isDown);
    recording.notePlayed (channelId, key, velocity, isDown);
}

void UiContext::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    if (!message.isNoteOnOrOff() && !message.isAllNotesOff() && !message.isAllSoundOff())
        return;

    const juce::ScopedLock lock (keyboardLock);
    keyboardMessages.push_back (message);
}

void UiContext::showKeyboardNotes()
{
    std::vector<juce::MidiMessage> messages;
    {
        const juce::ScopedLock lock (keyboardLock);
        messages.swap (keyboardMessages);
    }

    for (const juce::MidiMessage& message : messages)
    {
        if (!message.isNoteOnOrOff())
        {
            for (const std::pair<const int, juce::String>& note : std::exchange (keyboardNotes, {}))
            {
                markNote (note.second, note.first, false);
            }
            continue;
        }

        const int key = message.getNoteNumber();
        const juce::uint32 time = static_cast<juce::uint32> (message.getTimeStamp() * 1000.0);
        const std::map<int, juce::String>::iterator held = keyboardNotes.find (key);
        if (held != keyboardNotes.end())
        {
            markNote (held->second, key, false);
            recording.keyboardNote (held->second, key, 0.0f, false, time);
            keyboardNotes.erase (held);
        }
        if (message.isNoteOn())
        {
            const juce::String channelId = getSelectedChannel().getId();
            keyboardNotes[key] = channelId;
            markNote (channelId, key, true);
            recording.keyboardNote (channelId, key, message.getFloatVelocity(), true, time);
        }
    }
}

void UiContext::markNote (const juce::String& channelId, int key, bool isDown)
{
    if (isDown)
    {
        notesDown.insert ({channelId, key});
    }
    else
    {
        notesDown.erase ({channelId, key});
    }
    noteListeners.call ([&] (NoteListener& listener) { listener.noteChanged (channelId, key, isDown); });
}

bool UiContext::isNoteDown (const juce::String& channelId, int key) const { return notesDown.count ({channelId, key}) > 0; }

bool UiContext::isChannelHeard (const juce::String& channelId) const
{
    Pattern pattern = getSelectedPattern();
    const bool isMuted = project.findChannel (channelId).isMuted();
    return pattern.isValid() ? pattern.isHeard (pattern.getNoteList (channelId, false, nullptr), isMuted) : !isMuted;
}

void UiContext::toggleChannel (const juce::String& channelId, juce::UndoManager* undo)
{
    Pattern pattern = getSelectedPattern();
    if (pattern.isValid() && pattern.hasSolo())
    {
        NoteList list = pattern.getNoteList (channelId, true, undo);
        list.setSolo (!list.isSolo(), undo);
        return;
    }

    Channel channel = project.findChannel (channelId);
    channel.setMuted (!channel.isMuted(), undo);
}

void UiContext::toggleChannelSolo (const juce::String& channelId)
{
    Pattern pattern = getSelectedPattern();
    if (!pattern.isValid() || !project.findChannel (channelId).isValid())
        return;

    juce::UndoManager* undo = beginEdit (TRANS ("Solo"));
    const std::vector<NoteList> before = pattern.getNoteLists();
    const bool isAlone = std::all_of (before.begin(), before.end(), [&channelId] (const NoteList& list)
                                      { return list.isSolo() == (list.getChannelId() == channelId); });
    pattern.getNoteList (channelId, true, undo);
    for (NoteList& list : pattern.getNoteLists())
    {
        list.setSolo (!isAlone && list.getChannelId() == channelId, undo);
    }
}

void UiContext::toggleTrackSolo (int trackIndex)
{
    juce::UndoManager* undo = beginEdit (TRANS ("Solo"));
    std::vector<MuteItem> items;
    for (const Track& track : project.getTracks())
    {
        items.push_back (
            {juce::String (track.getIndex()), track.isMuted(), [track, undo] (bool muted) { Track (track).setMuted (muted, undo); }});
    }

    toggleSolo ("track", items, juce::String (trackIndex));
}

void UiContext::toggleInsertSolo (int insertIndex)
{
    juce::UndoManager* undo = beginEdit (TRANS ("Solo"));
    const bool solo = !project.getInsert (insertIndex).isSolo();
    for (MixerInsert& insert : project.getInserts())
    {
        insert.setSolo (solo && insert.getIndex() == insertIndex, undo);
    }
}

void UiContext::toggleSolo (const juce::String& group, const std::vector<MuteItem>& items, const juce::String& target)
{
    const juce::Identifier soloKey (group + "Solo");
    const juce::Identifier mutedKey (group + "SoloMuted");
    juce::ValueTree uiState = project.getUiState();
    juce::UndoManager* undo = continueEdit();
    const juce::String current = uiState[soloKey].toString();
    juce::StringArray muted = juce::StringArray::fromTokens (uiState[mutedKey].toString(), " ", "");
    if (current == target)
    {
        for (const MuteItem& item : items)
        {
            item.setMuted (muted.contains (item.id));
        }
        uiState.setProperty (soloKey, "", undo);
        return;
    }
    if (current.isEmpty())
    {
        muted.clear();
        for (const MuteItem& item : items)
        {
            if (item.muted)
            {
                muted.add (item.id);
            }
        }
        uiState.setProperty (mutedKey, muted.joinIntoString (" "), undo);
    }

    for (const MuteItem& item : items)
    {
        item.setMuted (item.id != target);
    }
    uiState.setProperty (soloKey, target, undo);
}

juce::int64 UiContext::getBeatTicks() const { return kPpq * 4 / project.getTimeSigDenominator(); }

juce::int64 UiContext::getBarTicks() const { return getBeatTicks() * project.getTimeSigNumerator(); }

MeterReading UiContext::getMeter (int insert) const
{
    if (!juce::isPositiveAndBelow (insert, kMaxMeters))
        return {};

    return meters[static_cast<size_t> (insert)];
}

void UiContext::updateRecording()
{
    const bool wasActive = recording.isActive();
    recording.update();
    if (!wasActive || recording.isActive() || engine.getTransportState().recordingEnd < 0)
        return;

    applySelectedMode();
    returnToStart();
}

void UiContext::timerCallback()
{
    if (requestedMode == engine.getTransportState().mode)
    {
        requestedMode.reset();
    }
    updateRecording();
    automation.update (engine.getTransportState());
    showKeyboardNotes();
    adoptEngineLoop();
    sendLoop();

    for (const MixerInsert& insert : project.getInserts())
    {
        const int index = insert.getIndex();
        if (!juce::isPositiveAndBelow (index, kMaxMeters))
            continue;

        const MeterReading reading = engine.getInsertMeter (index);
        MeterReading& meter = meters[static_cast<size_t> (index)];
        meter.peakL = juce::jmax (reading.peakL, meter.peakL * kMeterDecay);
        meter.peakR = juce::jmax (reading.peakR, meter.peakR * kMeterDecay);
        meter.rmsL = reading.rmsL;
        meter.rmsR = reading.rmsR;
    }
}

ModelView::ModelView (UiContext& c) : context (c), state (c.project.getState())
{
    state.addListener (this);
    context.automation.addListener (this);
}

ModelView::~ModelView()
{
    context.automation.removeListener (this);
    cancelPendingUpdate();
    state.removeListener (this);
}

bool ModelView::runCommand (EditCommand) { return false; }

bool ModelView::arrowPressed (juce::Point<int>, const juce::ModifierKeys&) { return false; }

bool ModelView::enterPressed() { return false; }

bool ModelView::escapePressed() { return false; }

void ModelView::handleAsyncUpdate()
{
    if (std::exchange (needsFullUpdate, false))
    {
        modelChanged();
        return;
    }

    valuesChanged();
}

void ModelView::updateEverything()
{
    needsFullUpdate = true;
    triggerAsyncUpdate();
}

void ModelView::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (tree.hasType (ids::NOTE) && !showsNotes())
        return;

    const std::array<juce::Identifier, 6> adjustable{ids::swing, ids::masterVolume, ids::bpm, ids::volume, ids::pan, ids::processorState};
    const std::array<juce::Identifier, 6> clipValues{ids::start, ids::length, ids::track, ids::gainDb, ids::fadeIn, ids::fadeOut};
    const bool changesClip = tree.hasType (ids::CLIP) && std::find (clipValues.begin(), clipValues.end(), property) != clipValues.end();
    if (!changesClip && !tree.hasType (ids::POINT) && std::find (adjustable.begin(), adjustable.end(), property) == adjustable.end())
    {
        updateEverything();
        return;
    }
    if (showsValue (tree, property))
    {
        triggerAsyncUpdate();
    }
}

void ModelView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (!child.hasType (ids::NOTE) || showsNotes())
    {
        updateEverything();
    }
}

void ModelView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int)
{
    if (!child.hasType (ids::NOTE) || showsNotes())
    {
        updateEverything();
    }
}

void ModelView::valueTreeChildOrderChanged (juce::ValueTree&, int, int) { updateEverything(); }
} // namespace syntra
