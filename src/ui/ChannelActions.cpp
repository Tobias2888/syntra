#include "ui/ChannelActions.h"

namespace syntra
{
namespace
{
    NoteList getEmptyList (Pattern& pattern, const juce::String& channelId, juce::UndoManager* undo)
    {
        NoteList list = pattern.getNoteList (channelId, true, undo);
        list.clear (undo);
        return list;
    }
} // namespace

void fillSteps (Pattern pattern, const juce::String& channelId, int every, int offset, juce::UndoManager* undo)
{
    if (!pattern.isValid() || every <= 0)
        return;

    NoteList list = getEmptyList (pattern, channelId, undo);
    for (juce::int64 start = offset * kStepTicks; start < pattern.getLengthTicks(); start += every * kStepTicks)
    {
        list.addNote (start, kStepTicks, kStepKey, kStepVelocity, undo);
    }
}

void randomiseSteps (Pattern pattern, const juce::String& channelId, juce::Random& random, juce::UndoManager* undo)
{
    if (!pattern.isValid())
        return;

    NoteList list = getEmptyList (pattern, channelId, undo);
    for (juce::int64 start = 0; start < pattern.getLengthTicks(); start += kStepTicks)
    {
        if (random.nextFloat() < 0.35f)
        {
            list.addNote (start, kStepTicks, kStepKey, 0.5f + random.nextFloat() * 0.45f, undo);
        }
    }
}

void rotateNotes (Pattern pattern, const juce::String& channelId, juce::int64 ticks, juce::UndoManager* undo)
{
    const NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, nullptr) : NoteList();
    if (!list.isValid())
        return;

    const juce::int64 length = pattern.getLengthTicks();
    for (Note& note : list.getNotes())
    {
        note.setStart ((note.getStart() + ticks % length + length) % length, undo);
    }
}

juce::ValueTree copyNotes (Pattern pattern, const juce::String& channelId)
{
    const NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, nullptr) : NoteList();
    juce::ValueTree notes ("NOTES");
    if (!list.isValid())
        return notes;

    for (Note& note : list.getNotes())
    {
        notes.appendChild (note.getTree().createCopy(), nullptr);
    }

    return notes;
}

void pasteNotes (Pattern pattern, const juce::String& channelId, const juce::ValueTree& notes, juce::UndoManager* undo)
{
    if (!pattern.isValid() || !notes.isValid())
        return;

    NoteList list = getEmptyList (pattern, channelId, undo);
    for (const juce::ValueTree& note : notes)
    {
        list.getTree().appendChild (note.createCopy(), undo);
    }
}

Channel cloneChannel (Project& project, const Channel& channel, juce::UndoManager* undo)
{
    Channel clone = project.addChannel (channel.getName(), channel.getProcessorType(), undo);
    clone.setProcessorState (channel.getProcessorState(), undo);
    clone.setColour (channel.getColourValue(), undo);
    clone.setMixerInsert (channel.getMixerInsert(), undo);
    clone.setVolume (channel.getVolume(), undo);
    clone.setPan (channel.getPan(), undo);
    clone.setPitch (channel.getPitch(), undo);

    juce::ValueTree tree = clone.getTree();
    juce::ValueTree parent = tree.getParent();
    parent.moveChild (parent.indexOf (tree), parent.indexOf (Channel (channel).getTree()) + 1, undo);
    return clone;
}

void moveChannel (Channel channel, int offset, juce::UndoManager* undo)
{
    juce::ValueTree parent = channel.getTree().getParent();
    const int index = parent.indexOf (channel.getTree());
    const int target = index + offset;
    if (juce::isPositiveAndBelow (target, parent.getNumChildren()))
    {
        parent.moveChild (index, target, undo);
    }
}

int findFreeInsert (const Project& project)
{
    const std::vector<Channel> channels = project.getChannels();
    for (const MixerInsert& insert : project.getInserts())
    {
        const int index = insert.getIndex();
        const bool used =
            std::any_of (channels.begin(), channels.end(), [index] (const Channel& channel) { return channel.getMixerInsert() == index; });
        if (index > 0 && !used)
            return index;
    }

    return 0;
}
} // namespace syntra
