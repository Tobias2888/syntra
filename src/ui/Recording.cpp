#include "ui/Recording.h"

#include "engine/RecordedNotes.h"
#include "model/SheetGrid.h"

namespace syntra
{
namespace
{
    const juce::Identifier kSilencedChannels ("recordingSilenced");
    const juce::Identifier kSilencedSolos ("recordingSilencedSolos");
    constexpr juce::uint32 kCountInGraceMs = 600;
    constexpr juce::uint32 kStartGraceMs = 600;
    constexpr double kEarlyBeats = 0.5;
    constexpr juce::int64 kShortestNote = kPpq / 32;
    constexpr juce::uint32 kTrimDelayMs = 250;
    constexpr double kGrowAheadSeconds = 0.5;
} // namespace

Recording::Recording (Project& p, EngineFacade& e) : project (p), engine (e), metronome (e) { restoreOthers(); }

Recording::~Recording()
{
    stopTimer();
    trimPattern();
    restoreOthers();
}

void Recording::setOptions (const RecordingOptions& newOptions)
{
    options = newOptions;
    applyOptions();
    if (active)
    {
        restoreOthers();
        silenceOthers();
    }
    updateMetronome();
}

void Recording::setArmed (bool shouldRecord)
{
    if (armed == shouldRecord)
        return;

    armed = shouldRecord;
    applyOptions();
    engine.setRecordArmed (armed);
    if (!armed && countingIn)
    {
        cancel();
    }
    update();
}

void Recording::applyOptions()
{
    if (!armed)
        return;

    project.setRecordQuantize (options.quantizeTicks);
    project.setRecordReplaceMode (options.replacesNotes);
}

void Recording::start()
{
    if (!armed)
    {
        engine.play();
        return;
    }

    resetTake();
    trimAt.reset();
    project.getUndoManager().beginNewTransaction (TRANS ("Record"));
    active = true;
    starting = true;
    startDeadline = juce::Time::getMillisecondCounter() + kStartGraceMs;
    metronomeSuppressed = false;
    silenceOthers();
    if (options.countInBars <= 0)
    {
        engine.play();
        updateMetronome();
        return;
    }

    const int beats = options.countInBars * project.getTimeSigNumerator();
    const double beatMs = 60000.0 / project.getBpm() * 4.0 / project.getTimeSigDenominator();
    countingIn = true;
    countInDeadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (beats * beatMs) + kCountInGraceMs;
    metronome.startCountIn (beats);
    updateMetronome();
    startTimer (1);
}

void Recording::cancel()
{
    finishTake();
    stopTimer();
    countingIn = false;
    starting = false;
    active = false;
    metronome.cancelCountIn();
    restoreOthers();
    updateMetronome();
}

void Recording::timerCallback()
{
    if (metronome.isCountInDone() || juce::Time::getMillisecondCounter() > countInDeadline)
    {
        finishCountIn();
    }
}

void Recording::finishCountIn()
{
    stopTimer();
    countingIn = false;
    startTime = juce::Time::getMillisecondCounter();
    startTick = engine.getTransportState().tick;
    startDeadline = startTime + kStartGraceMs;
    engine.play();
    updateMetronome();
    writeEarlyNotes();
}

void Recording::notePlayed (const juce::String& channelId, int key, float velocity, bool isDown)
{
    const juce::uint32 now = juce::Time::getMillisecondCounter();
    if (!isDown)
    {
        releaseNote (channelId, key, now);
        return;
    }

    const bool playing = engine.getTransportState().playing;
    if (armed && (countingIn || playing))
    {
        pressNote (channelId, key, velocity, now, countingIn);
    }
}

void Recording::keyboardNote (const juce::String& channelId, int key, float velocity, bool isDown, juce::uint32 time)
{
    if (!isDown)
    {
        releaseNote (channelId, key, time);
        return;
    }

    if (armed && active && (countingIn || time < startTime))
    {
        pressNote (channelId, key, velocity, time, true);
    }
}

void Recording::pressNote (const juce::String& channelId, int key, float velocity, juce::uint32 time, bool early)
{
    releaseNote (channelId, key, time);

    PlayedNote note;
    note.channelId = channelId;
    note.key = key;
    note.velocity = velocity;
    note.start = engine.getTransportState().tick;
    note.pressedAt = time;
    note.early = early;
    playedNotes.push_back (note);
}

void Recording::releaseNote (const juce::String& channelId, int key, juce::uint32 time)
{
    const std::vector<PlayedNote>::iterator found =
        std::find_if (playedNotes.begin(), playedNotes.end(), [&] (const PlayedNote& note)
                      { return note.channelId == channelId && note.key == key && !note.releasedAt.has_value(); });
    if (found == playedNotes.end())
        return;

    found->releasedAt = time;
    if (countingIn)
        return;

    const PlayedNote note = *found;
    playedNotes.erase (found);
    writeNote (note);
}

void Recording::writeEarlyNotes()
{
    const std::vector<PlayedNote> notes = playedNotes;
    playedNotes.clear();
    for (const PlayedNote& note : notes)
    {
        if (note.releasedAt.has_value())
        {
            writeNote (note);
        }
        else
        {
            playedNotes.push_back (note);
        }
    }
}

bool Recording::isCloseToStart (const PlayedNote& note) const
{
    const double beatMs = 60000.0 / project.getBpm() * 4.0 / project.getTimeSigDenominator();
    return note.pressedAt >= startTime || startTime - note.pressedAt <= beatMs * kEarlyBeats;
}

void Recording::writeNote (const PlayedNote& note)
{
    Pattern pattern = project.getCurrentPattern();
    if (!pattern.isValid() || !project.findChannel (note.channelId).isValid() || (note.early && !isCloseToStart (note)))
        return;

    const TransportState transport = engine.getTransportState();
    const juce::int64 patternLength = juce::jmax ((juce::int64) 1, pattern.getLengthTicks());
    const juce::int64 pressedTick = note.early ? startTick : note.start;
    const juce::int64 cutLength = transport.recordingEnd > pressedTick ? transport.recordingEnd - pressedTick : kPpq / 4;
    juce::int64 length = transport.playing ? transport.tick - pressedTick : cutLength;
    if (note.early && note.releasedAt.has_value() && *note.releasedAt <= startTime)
    {
        length = static_cast<juce::int64> ((*note.releasedAt - note.pressedAt) * project.getBpm() / 60000.0 * kPpq);
    }
    else if (length < 0)
    {
        length += patternLength;
    }

    juce::UndoManager& undo = project.getUndoManager();
    if (undo.getCurrentTransactionName() != TRANS ("Record"))
    {
        undo.beginNewTransaction (TRANS ("Record"));
    }

    NoteList list = pattern.getNoteList (note.channelId, true, &undo);
    const juce::int64 played = ((pressedTick % patternLength) + patternLength) % patternLength;
    const juce::int64 start = quantizeRecorded (played, options.quantizeTicks, transport, patternLength);
    list.addNote (start, juce::jlimit (kShortestNote, patternLength, length), note.key, note.velocity, &undo);
    keepOnSheet (pattern, list, &undo);
}

void Recording::finishTake()
{
    const std::vector<PlayedNote> notes = std::exchange (playedNotes, {});
    if (!countingIn)
    {
        for (const PlayedNote& note : notes)
        {
            writeNote (note);
        }
    }
    if (growth.has_value())
    {
        trimAt = juce::Time::getMillisecondCounter() + kTrimDelayMs;
    }
    resetTake();
}

void Recording::growPattern (const TransportState& transport)
{
    Pattern pattern = project.getCurrentPattern();
    if (growth.has_value() && (!pattern.isValid() || pattern.getId() != growth->patternId))
    {
        trimPattern();
    }
    if (!pattern.isValid() || transport.mode != PlayMode::Pattern)
        return;

    const juce::int64 bar = juce::jmax (1, kPpq * 4 * project.getTimeSigNumerator() / project.getTimeSigDenominator());
    const juce::int64 ahead = static_cast<juce::int64> (kGrowAheadSeconds * project.getBpm() / 60.0 * kPpq);
    const juce::int64 length = pattern.getLengthTicks();
    if (growth.has_value() && growth->grown != length)
    {
        growth.reset();
    }
    const bool hasSection = transport.loopEnd > transport.loopStart && transport.loopEnd <= length;
    if (hasSection || transport.tick + ahead < length)
        return;

    const juce::int64 grown = ((transport.tick + ahead) / bar + 1) * bar;
    growth = Growth{pattern.getId(), growth.has_value() ? growth->original : length, grown};
    pattern.setLengthTicks (grown, nullptr);
}

void Recording::trimPattern()
{
    trimAt.reset();
    const std::optional<Growth> finished = std::exchange (growth, std::nullopt);
    Pattern pattern = finished.has_value() ? project.findPattern (finished->patternId) : Pattern();
    if (!pattern.isValid() || pattern.getLengthTicks() != finished->grown)
        return;

    const juce::int64 beat = kPpq * 4 / project.getTimeSigDenominator();
    const juce::int64 bar = juce::jmax ((juce::int64) 1, beat * project.getTimeSigNumerator());
    juce::int64 needed = finished->original;
    for (const NoteList& list : pattern.getNoteLists())
    {
        for (const Note& note : list.getNotes())
        {
            const juce::int64 end = juce::jmax (note.getStart() + 1, note.getStart() + note.getLength() - beat / 2);
            if (end > needed)
            {
                needed = (end + bar - 1) / bar * bar;
            }
        }
    }

    pattern.setLengthTicks (finished->original, nullptr);
    if (needed > finished->original)
    {
        pattern.setLengthTicks (needed, &project.getUndoManager());
    }
}

void Recording::resetTake()
{
    playedNotes.clear();
    startTime = 0;
    startTick = 0;
}

void Recording::toggleMetronome()
{
    metronomeOn = !metronome.isEnabled();
    metronomeSuppressed = !metronomeOn;
    updateMetronome();
}

void Recording::updateMetronome()
{
    const bool helpsRecording = active && options.metronome && !metronomeSuppressed;
    metronome.setEnabled (countingIn || metronomeOn || helpsRecording);
}

void Recording::update()
{
    const juce::int64 beatTicks = kPpq * 4 / project.getTimeSigDenominator();
    metronome.setMetre (beatTicks, project.getTimeSigNumerator());
    if (countingIn)
        return;

    const TransportState transport = engine.getTransportState();
    const bool playing = transport.playing;
    if (playing || juce::Time::getMillisecondCounter() > startDeadline)
    {
        starting = false;
    }

    const bool shouldBeActive = armed && (playing || starting);
    if (shouldBeActive && (!active || silencedFor != project.getSelectedChannel().getId()))
    {
        restoreOthers();
        silenceOthers();
    }
    if (!shouldBeActive && active)
    {
        finishTake();
        restoreOthers();
        metronomeSuppressed = false;
    }

    active = shouldBeActive;
    if (active && playing)
    {
        growPattern (transport);
    }
    if (trimAt.has_value() && juce::Time::getMillisecondCounter() >= *trimAt)
    {
        trimPattern();
    }
    updateMetronome();
}

void Recording::silenceOthers()
{
    silencedFor = project.getSelectedChannel().getId();
    if (options.playsOtherChannels)
        return;

    juce::StringArray silenced;
    for (Channel& channel : project.getChannels())
    {
        if (channel.getId() == silencedFor || channel.isMuted())
            continue;

        channel.setMuted (true, nullptr);
        silenced.add (channel.getId());
    }
    project.getUiState().setProperty (kSilencedChannels, silenced.joinIntoString (" "), nullptr);

    juce::StringArray solos;
    for (const Pattern& pattern : project.getPatterns())
    {
        for (NoteList& list : pattern.getNoteLists())
        {
            if (!list.isSolo() || list.getChannelId() == silencedFor)
                continue;

            list.setSolo (false, nullptr);
            solos.add (pattern.getId() + "/" + list.getChannelId());
        }
    }
    project.getUiState().setProperty (kSilencedSolos, solos.joinIntoString (" "), nullptr);
}

void Recording::restoreOthers()
{
    juce::ValueTree uiState = project.getUiState();
    const juce::StringArray silenced = juce::StringArray::fromTokens (uiState[kSilencedChannels].toString(), " ", "");
    const juce::StringArray solos = juce::StringArray::fromTokens (uiState[kSilencedSolos].toString(), " ", "");
    uiState.removeProperty (kSilencedChannels, nullptr);
    uiState.removeProperty (kSilencedSolos, nullptr);
    for (const juce::String& solo : solos)
    {
        Pattern pattern = project.findPattern (solo.upToFirstOccurrenceOf ("/", false, false));
        NoteList list = pattern.isValid() ? pattern.getNoteList (solo.fromFirstOccurrenceOf ("/", false, false), false, nullptr) : NoteList();
        if (list.isValid())
        {
            list.setSolo (true, nullptr);
        }
    }
    for (const juce::String& id : silenced)
    {
        Channel channel = project.findChannel (id);
        if (channel.isValid())
        {
            channel.setMuted (false, nullptr);
        }
    }
}
} // namespace syntra
