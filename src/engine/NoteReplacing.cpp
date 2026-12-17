#include "engine/Engine.h"

namespace syntra
{
void Engine::beginNoteTake (bool alreadyPlaying)
{
    if (!recordArmed)
        return;

    if (undoManager.getCurrentTransactionName() != TRANS ("Record") || undoManager.getNumActionsInCurrentTransaction() > 0)
    {
        undoManager.beginNewTransaction (TRANS ("Record"));
    }
    replacing = Replacing();
    replacing->run = renderer.getRun();
    replacing->sweptTo = alreadyPlaying ? replacing->run.position : -1;
    replacing->playId = playCount;
    rememberOldNotes();
}

void Engine::rememberOldNotes()
{
    Project view (project);
    const Channel channel = view.getSelectedChannel();
    Pattern pattern = view.getCurrentPattern();
    if (!channel.isValid() || !pattern.isValid())
        return;

    const std::pair<juce::String, juce::String> key (pattern.getId(), channel.getId());
    if (replacing->oldNotes.count (key) == 0)
    {
        const NoteList list = pattern.getNoteList (channel.getId(), false, nullptr);
        replacing->oldNotes[key] = list.isValid() ? list.getNotes() : std::vector<Note>();
    }
    replacing->current = key;
}

void Engine::continueRecordEdit()
{
    if (undoManager.getCurrentTransactionName() != TRANS ("Record"))
    {
        undoManager.beginNewTransaction (TRANS ("Record"));
    }
}

void Engine::replacePassedNotes()
{
    if (!replacing.has_value() || renderer.getPlayId() < replacing->playId)
        return;

    const TransportState transport = renderer.getTransportState();
    const bool reachedEnd = !transport.playing && transport.recordingEnd >= 0;
    if (!transport.playing && !reachedEnd)
        return;

    const Renderer::Run run = renderer.getRun();
    if (run.start >= 0 && (run.start != replacing->run.start || replacing->sweptTo < 0 || run.position < replacing->sweptTo))
    {
        replacing->sweptTo = run.start;
        replacing->run = run;
    }
    rememberOldNotes();

    const juce::int64 from = replacing->sweptTo;
    const juce::int64 to = reachedEnd ? (juce::int64) transport.recordingEnd : run.position;
    if (from >= 0 && to > from && transport.mode == PlayMode::Pattern && Project (project).isRecordReplaceMode())
    {
        for (Note& note : replacing->oldNotes[replacing->current])
        {
            replaceNote (note, from, to);
        }
    }

    replacing->sweptTo = juce::jmax (from, to);
    if (reachedEnd)
    {
        replacing.reset();
    }
}

void Engine::replaceNote (Note& note, juce::int64 from, juce::int64 to)
{
    juce::ValueTree list = note.getTree().getParent();
    const juce::int64 start = note.getStart();
    const juce::int64 end = start + note.getLength();
    if (!list.isValid() || end <= from || start >= to)
        return;

    continueRecordEdit();
    if (start < from)
    {
        note.setLength (from - start, &undoManager);
        return;
    }
    if (end <= to)
    {
        list.removeChild (note.getTree(), &undoManager);
        return;
    }

    note.setStart (to, &undoManager);
    note.setLength (end - to, &undoManager);
}
} // namespace syntra
