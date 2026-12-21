#include "ui/ChannelActions.h"

#include "model/SheetGrid.h"
#include "ui/Scale.h"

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

    const juce::Identifier kBlock ("BLOCK");
    const juce::Identifier kBlockRow ("ROW");
    const juce::Identifier kBlockLength ("blockLength");
    const juce::Identifier kBlockSteps ("steps");
    const juce::Identifier kOnlyInClips ("onlyInClips");

    std::vector<Note> findNotes (Pattern& pattern, const juce::String& channelId, juce::int64 start, juce::int64 length)
    {
        const NoteList list = pattern.getNoteList (channelId, false, nullptr);
        std::vector<Note> notes = list.isValid() ? list.getNotes() : std::vector<Note>();
        notes.erase (std::remove_if (notes.begin(), notes.end(), [start, length] (const Note& note)
                                     { return note.getStart() < start || note.getStart() >= start + length; }),
                     notes.end());
        return notes;
    }

    juce::int64 roundUp (juce::int64 value, juce::int64 unit) { return (value + unit - 1) / unit * unit; }

    void moveInParent (const juce::ValueTree& tree, int offset, juce::UndoManager* undo)
    {
        juce::ValueTree parent = tree.getParent();
        const int index = parent.indexOf (tree);
        if (offset != 0 && juce::isPositiveAndBelow (index + offset, parent.getNumChildren()))
        {
            parent.moveChild (index, index + offset, undo);
        }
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
    keepOnSheet (pattern, list, undo);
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
    keepOnSheet (pattern, list, undo);
}

juce::ValueTree copyBlock (Pattern pattern, const juce::StringArray& channelIds, juce::int64 start, juce::int64 length)
{
    juce::ValueTree block (kBlock);
    block.setProperty (kBlockLength, length, nullptr);
    for (const juce::String& id : channelIds)
    {
        juce::ValueTree row (kBlockRow);
        for (const Note& note : findNotes (pattern, id, start, length))
        {
            Note copy (Note (note).getTree().createCopy());
            copy.setStart (note.getStart() - start, nullptr);
            row.appendChild (copy.getTree(), nullptr);
        }
        block.appendChild (row, nullptr);
    }

    return block;
}

void pasteBlock (Pattern pattern, const juce::StringArray& channelIds, juce::int64 start, const juce::ValueTree& block,
                 juce::UndoManager* undo)
{
    for (int i = 0; i < juce::jmin (channelIds.size(), block.getNumChildren()); ++i)
    {
        const juce::ValueTree row = block.getChild (i);
        const std::optional<std::vector<int>> steps = getStepLimit (row);
        if (!steps.has_value())
        {
            clearBlock (pattern, channelIds[i], start, getBlockLength (block), undo);
        }
        for (const int step : steps.value_or (std::vector<int>()))
        {
            clearBlock (pattern, channelIds[i], start + step * kStepTicks, kStepTicks, undo);
        }
        if (row.getNumChildren() == 0)
            continue;

        NoteList list = pattern.getNoteList (channelIds[i], true, undo);
        for (const juce::ValueTree& note : row)
        {
            Note copy (note.createCopy());
            copy.setStart (copy.getStart() + start, nullptr);
            list.getTree().appendChild (copy.getTree(), undo);
        }
        keepOnSheet (pattern, list, undo);
    }
}

void clearBlock (Pattern pattern, const juce::StringArray& channelIds, juce::int64 start, juce::int64 length, juce::UndoManager* undo)
{
    for (const juce::String& id : channelIds)
    {
        NoteList list = pattern.getNoteList (id, false, nullptr);
        for (const Note& note : findNotes (pattern, id, start, length))
        {
            list.removeNote (note, undo);
        }
    }
}

void limitToSteps (juce::ValueTree blockRow, const std::vector<int>& steps)
{
    juce::StringArray names;
    for (const int step : steps)
    {
        names.add (juce::String (step));
    }
    blockRow.setProperty (kBlockSteps, names.joinIntoString (" "), nullptr);

    for (int i = blockRow.getNumChildren(); --i >= 0;)
    {
        const int step = static_cast<int> (Note (blockRow.getChild (i)).getStart() / kStepTicks);
        if (std::find (steps.begin(), steps.end(), step) == steps.end())
        {
            blockRow.removeChild (i, nullptr);
        }
    }
}

std::optional<std::vector<int>> getStepLimit (const juce::ValueTree& blockRow)
{
    if (!blockRow.hasProperty (kBlockSteps))
        return std::nullopt;

    std::vector<int> steps;
    for (const juce::String& name : juce::StringArray::fromTokens (blockRow[kBlockSteps].toString(), " ", ""))
    {
        steps.push_back (name.getIntValue());
    }

    return steps;
}

juce::int64 getBlockLength (const juce::ValueTree& block) { return static_cast<juce::int64> (block[kBlockLength]); }

juce::int64 findRepeatLength (const std::vector<Note>& notes, juce::int64 snap, juce::int64 beat, juce::int64 bar)
{
    if (notes.empty())
        return bar;

    juce::int64 first = notes.front().getStart();
    juce::int64 last = first;
    juce::int64 end = 0;
    for (const Note& note : notes)
    {
        first = juce::jmin (first, note.getStart());
        last = juce::jmax (last, note.getStart());
        end = juce::jmax (end, note.getStart() + note.getLength());
    }
    if (first == last)
        return roundUp (end - first, snap);

    const juce::int64 needed = end - first / beat * beat;
    return needed <= beat * 2 && beat * 2 < bar ? roundUp (needed, beat) : roundUp (needed, bar);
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
    Scale::loadForChannel (project.getUiState(), channel.getId()).storeForChannel (project.getUiState(), clone.getId());

    juce::ValueTree tree = clone.getTree();
    for (const juce::ValueTree& child : Channel (channel).getTree())
    {
        tree.appendChild (child.createCopy(), undo);
    }
    juce::ValueTree parent = tree.getParent();
    parent.moveChild (parent.indexOf (tree), parent.indexOf (Channel (channel).getTree()) + 1, undo);
    return clone;
}

Pattern clonePattern (Project& project, const Pattern& pattern, juce::UndoManager* undo)
{
    const juce::ValueTree source = Pattern (pattern).getTree();
    Pattern clone = project.addPattern (pattern.getName(), undo);
    juce::ValueTree tree = clone.getTree();
    for (int i = 0; i < source.getNumProperties(); ++i)
    {
        const juce::Identifier property = source.getPropertyName (i);
        if (property != ids::id)
        {
            tree.setProperty (property, source[property], undo);
        }
    }
    for (const juce::ValueTree& child : source)
    {
        tree.appendChild (child.createCopy(), undo);
    }

    juce::ValueTree parent = tree.getParent();
    parent.moveChild (parent.indexOf (tree), parent.indexOf (source) + 1, undo);
    return clone;
}

void moveChannel (Channel channel, int offset, juce::UndoManager* undo) { moveInParent (channel.getTree(), offset, undo); }

bool isInPattern (const Pattern& pattern, const juce::String& channelId)
{
    const std::vector<NoteList> lists = pattern.getNoteLists();
    return std::any_of (lists.begin(), lists.end(), [&channelId] (const NoteList& list) { return list.getChannelId() == channelId; });
}

bool isInOtherPattern (const Project& project, const Pattern& pattern, const juce::String& channelId)
{
    const std::vector<Pattern> patterns = project.getPatterns();
    return std::any_of (patterns.begin(), patterns.end(),
                        [&] (const Pattern& other) { return other != pattern && isInPattern (other, channelId); });
}

std::vector<Channel> getPatternChannels (const Project& project, const Pattern& pattern)
{
    std::vector<Channel> channels = project.getChannels();
    juce::StringArray ids;
    for (const NoteList& list : pattern.isValid() ? pattern.getNoteLists() : std::vector<NoteList>())
    {
        ids.add (list.getChannelId());
    }

    channels.erase (
        std::remove_if (channels.begin(), channels.end(), [&ids] (const Channel& channel) { return !ids.contains (channel.getId()); }),
        channels.end());
    return channels;
}

void addToPattern (Pattern pattern, const juce::String& channelId, juce::UndoManager* undo)
{
    if (pattern.isValid() && channelId.isNotEmpty())
    {
        pattern.getNoteList (channelId, true, undo);
    }
}

void copyToPattern (const Pattern& source, const juce::String& sourceChannelId, Pattern target, const juce::String& targetChannelId,
                    juce::UndoManager* undo)
{
    if (!target.isValid() || targetChannelId.isEmpty())
        return;

    const std::vector<NoteList> before = target.getNoteLists();
    const bool isEmptyPattern = std::all_of (before.begin(), before.end(), [] (const NoteList& list) { return list.getNotes().empty(); });
    NoteList copy = target.getNoteList (targetChannelId, true, undo);
    const NoteList original = source.isValid() ? Pattern (source).getNoteList (sourceChannelId, false, nullptr) : NoteList();
    if (!original.isValid() || original.getNotes().empty() || !copy.getNotes().empty())
        return;

    const juce::ValueTree from = NoteList (original).getTree();
    juce::ValueTree to = copy.getTree();
    for (int i = 0; i < from.getNumProperties(); ++i)
    {
        const juce::Identifier property = from.getPropertyName (i);
        if (property != ids::channelId && (property != ids::solo || source == target))
        {
            to.setProperty (property, from[property], undo);
        }
    }
    for (const juce::ValueTree& child : from)
    {
        to.appendChild (child.createCopy(), undo);
    }
    keepOnSheet (target, copy, undo);
    if (isEmptyPattern && source.getLengthTicks() > target.getLengthTicks())
    {
        target.setLengthTicks (source.getLengthTicks(), undo);
    }
}

void removeFromPattern (Pattern pattern, const juce::String& channelId, juce::UndoManager* undo)
{
    NoteList list = pattern.isValid() ? pattern.getNoteList (channelId, false, undo) : NoteList();
    if (list.isValid())
    {
        pattern.getTree().removeChild (list.getTree(), undo);
    }
}

void placeChannel (const Project& project, const Pattern& pattern, const Channel& channel, int index, juce::UndoManager* undo)
{
    const std::vector<Channel> all = project.getChannels();
    const std::vector<Channel> shown = getPatternChannels (project, pattern);
    if (shown.empty() || !channel.isValid())
        return;

    const auto findIndex = [&all] (const Channel& wanted)
    { return static_cast<int> (std::find (all.begin(), all.end(), wanted) - all.begin()); };
    const bool atEnd = index >= static_cast<int> (shown.size());
    const int target = atEnd ? findIndex (shown.back()) + 1 : findIndex (shown[static_cast<size_t> (juce::jmax (0, index))]);
    moveChannel (channel, getMoveOffset (findIndex (channel), target), undo);
}

void movePattern (Pattern pattern, int offset, juce::UndoManager* undo) { moveInParent (pattern.getTree(), offset, undo); }

void moveListedPattern (const Project& project, const Pattern& pattern, int offset, juce::UndoManager* undo)
{
    const std::vector<Pattern> all = project.getPatterns();
    const std::vector<Pattern> listed = getListedPatterns (project);
    const std::ptrdiff_t target = std::find (listed.begin(), listed.end(), pattern) - listed.begin() + offset;
    if (!juce::isPositiveAndBelow (target, static_cast<std::ptrdiff_t> (listed.size())))
        return;

    const std::vector<Pattern>::const_iterator from = std::find (all.begin(), all.end(), pattern);
    const std::vector<Pattern>::const_iterator to = std::find (all.begin(), all.end(), listed[static_cast<size_t> (target)]);
    movePattern (pattern, static_cast<int> (to - from), undo);
}

bool isListed (const Pattern& pattern) { return !static_cast<bool> (Pattern (pattern).getTree()[kOnlyInClips]); }

void setListed (Pattern pattern, bool shouldBeListed, juce::UndoManager* undo)
{
    if (shouldBeListed)
    {
        pattern.getTree().removeProperty (kOnlyInClips, undo);
    }
    else
    {
        pattern.getTree().setProperty (kOnlyInClips, true, undo);
    }
}

std::vector<Pattern> getListedPatterns (const Project& project)
{
    std::vector<Pattern> patterns = project.getPatterns();
    std::erase_if (patterns, [] (const Pattern& pattern) { return !isListed (pattern); });
    return patterns;
}

void removeUnusedPatterns (Project& project)
{
    const std::vector<Clip> clips = project.getClips();
    for (const Pattern& pattern : project.getPatterns())
    {
        const bool isUsed = std::any_of (clips.begin(), clips.end(), [&pattern] (const Clip& clip)
                                         { return clip.getKind() == "pattern" && clip.getRefId() == pattern.getId(); });
        if (!isListed (pattern) && !isUsed)
        {
            project.removePattern (pattern.getId(), nullptr);
        }
    }
}

int getMoveOffset (int from, int insertionIndex) { return insertionIndex > from ? insertionIndex - from - 1 : insertionIndex - from; }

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
